<script lang="ts">
  import { frame as perfFrame, timed, perfOff } from "$lib/local-perf";
  import { pageScroll } from "$lib/layout/page-scroll";
  // After the whirlpool: the three strips come back out of the emptiness as
  // raw characters (evenly spaced, grey: not understood yet), cross the
  // processor (the one line across them, in the middle) and become words in
  // the colours of what they are, with space between them. The strips close
  // into a point on the right exactly as they opened from one on the left.
  // Further down the page greys toward a horizon and is white again at it;
  // from there comes what they were all along: one big file of Range, fully
  // coloured, that keeps scrolling down the page.
  //
  // Toward both points the strips recede: they lie on a surface that runs
  // away from the reader, so each letter narrows, shrinks and slants with it,
  // and the letters draw together the further off they are.
  //
  // All this is in space, down to the horizon, and a white ball covers the
  // processor's line (SpaceBall.svelte): the raw characters go in behind its
  // edge, and words appear inside it.
  //
  // The strips and the file move only with the page: scrolling is what
  // processes them, and scrolling back takes it back.
  import { getContext, onMount } from "svelte";
  import { createPageLayer } from "$lib/layout/page-layer";
  import { processorFile, processorStrips, type Word } from "$lib/processor-strips";
  import type { StripName } from "$lib/black-hole-strip";
  import { spaceBall } from "$lib/space-ball";
  import { RANGE_SOUND_MANAGER_CONTEXT, type RangeSoundManager } from "$lib/audio/sound-manager";
  import { getIntroduction } from "$lib/intro/introduction";

  // Tunables.
  const ORDER: StripName[] = ["math", "ml", "view"];
  const LABELS: Record<StripName, string> = { math: "Math →", ml: "ML →", view: "View →" };
  const SECTION_HEIGHTS = 2.67; // the section's height, in window heights (as in its style below)
  const PROCESSOR_AT = 0.5; // where the processor's line is, at a fraction of the width
  const FONT_SIZE = 18; // px, desktop (phone: 12)
  const LINE_GAP = 3.4; // between the three lines, in font sizes
  const LINES_TOP = 0.22; // where the first line is, in window heights from the section's top
  const EDGE = 64; // px from the window's edges to the points the strips open from and close into (phone: 28)
  const LABEL_SIZE = 12; // px, the strips' labels
  const LABEL_GAP = 16; // px between them: they stand where the opening strips are this far apart
  const EMERGE = 0.2; // the strips recede to their points over this much of the width
  const BALL = 5.4; // the white ball's radius on the processor, in font sizes (SpaceBall's STRIPS_BALL)
  const FLAT_ARC = 1.6; // the strips lie flat inside a circle this many times the white ball, round the same middle
  const FLAT_ARC_PHONE = 1.15; // on a phone it is hardly larger than the ball: the strips grow nearly all the way to it
  const CHARS_PER_WINDOW = 26; // how far the raw strips move over a window height of scroll
  const FILE_TOP = 0.57; // the horizon the file comes from: window heights from the section's top
  const HORIZON_ABOVE = 0.085; // window heights over which the page greys toward it, from above
  const HORIZON_EDGE = 5; // px over which the grey gives way to white there
  const HORIZON_GREY = 0.06; // how grey it gets (0 to 1, of the ink)
  const FILE_SIZE = 15; // px, the file's code (phone: 9)
  const FILE_LEADING = 1.75; // its lines' height, in font sizes
  const FILE_COLUMNS = 80; // the width the file is centred by; longer lines run on
  const FILE_LINES_PER_WINDOW = 8; // how far it moves over a window height of scroll
  const FILE_OPEN = 0.09; // window heights below it over which its lines fade in
  const FILE_FADE = 0.5; // and over which they fade at the section's end
  const RAW_FADE = 0.12; // fraction of the window over which raw characters fade into the processor
  const WORD_FADE = 4.5; // font sizes after the processor over which words appear

  let section: HTMLElement;
  let canvas: HTMLCanvasElement;

  const soundManager = getContext<RangeSoundManager | undefined>(RANGE_SOUND_MANAGER_CONTEXT);
  // In the introduction the processor is in its places (the ball of space
  // finds it there).
  const places = getIntroduction()?.places;

  // Per strip: tokens with where their characters start (whitespace gone),
  // and the cumulative token count before each character.
  type Prepared = { tokens: (Word & { start: number; index: number })[]; length: number; count: number; tokenOf: Int32Array };
  const prepared = Object.fromEntries(ORDER.map((name) => {
    let start = 0;
    const tokens = processorStrips[name].map((token, index) => {
      const entry = { ...token, start, index };
      start += token.text.length;
      return entry;
    });
    const tokenOf = new Int32Array(start);
    for (const token of tokens) tokenOf.fill(token.index, token.start, token.start + token.text.length);
    return [name, { tokens, length: start, count: tokens.length, tokenOf }];
  })) as Record<StripName, Prepared>;

  onMount(() => {
    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    const context = canvas.getContext("2d")!;
    const style = getComputedStyle(section);
    // How a word looks: the same variables the page's code reads.
    type Look = { colour: string; weight: string; slant: string };
    const looks = new Map<string, Look>();
    const lookOf = ({ role = "plain", declaration, depth = 0 }: Omit<Word, "text">): Look => {
      const colourName = declaration ? `--declared-${Math.max(0, Math.min(2, depth))}` : `--role-${role}`;
      const key = `${colourName} ${role}`;
      let look = looks.get(key);
      if (!look) {
        look = {
          colour: style.getPropertyValue(colourName).trim() || "#333",
          weight: style.getPropertyValue(`${colourName}-weight`).trim() || "400",
          slant: style.getPropertyValue(`--role-${role}-style`).trim() || "normal",
        };
        looks.set(key, look);
      }
      return look;
    };
    const ink = "21 27 35"; // the page's ink (--ink), as red, green, blue
    const raw = style.getPropertyValue("--role-punctuation").trim() || "#999";
    const family = style.getPropertyValue("--font-geist-mono").trim() || "ui-monospace, monospace";

    let width = 0;
    let edge = EDGE;
    let height = 0;
    let ratio = 1;
    let size = FONT_SIZE;
    let advance = 10.8;
    const layer = createPageLayer(section, canvas);
    let sectionTop = 0;
    let sectionHeight = 0;
    let scroll = pageScroll.y;
    let flow = 0; // the strips' position, in characters
    let fileFlow = 0; // the file's position, in lines
    let fileSize = FILE_SIZE;
    let fileAdvance = 9;
    const scriptTimes: number[] = [];

    // Every piece of text is drawn once into its own small canvas (a
    // sprite) and then only copied, so a frame does no text layout.
    type Sprite = { image: HTMLCanvasElement; width: number; height: number; base: number };
    let sprites = new Map<string, Sprite>();
    const PAD = 2;
    function sprite(text: string, colour: string, px: number, weight = "400", slant = "normal"): Sprite {
      const key = `${px} ${weight} ${slant}\u0000${colour}\u0000${text}`;
      const found = sprites.get(key);
      if (found) return found;
      const scale = ratio * 2;
      const font = `${slant} ${weight} ${px}px ${family}`;
      context.font = font;
      const spriteWidth = Math.ceil(context.measureText(text).width) + PAD * 2;
      const spriteHeight = Math.ceil(px * 1.5);
      const image = document.createElement("canvas");
      image.width = Math.max(1, Math.ceil(spriteWidth * scale));
      image.height = Math.max(1, Math.ceil(spriteHeight * scale));
      const drawing = image.getContext("2d")!;
      drawing.scale(scale, scale);
      drawing.font = font;
      drawing.fillStyle = colour;
      drawing.fillText(text, PAD, px * 1.1);
      const made = { image, width: spriteWidth, height: spriteHeight, base: px * 1.1 };
      sprites.set(key, made);
      return made;
    }
    // At its own place, text's baseline at y.
    const put = (made: Sprite, x: number, y: number) =>
      context.drawImage(made.image, x - PAD, y - made.base, made.width, made.height);
    // A line of the file, drawn once when it first shows and dropped when it
    // has flowed out of the window.
    const lineSprites = new Map<number, HTMLCanvasElement>();
    const fileLeading = () => fileSize * FILE_LEADING;
    function lineSprite(index: number) {
      let image = lineSprites.get(index);
      if (image) return image;
      const line = processorFile[index];
      const columns = line.indent + line.tokens.reduce((sum, token) => sum + token.text.length, 0);
      image = document.createElement("canvas");
      image.width = Math.max(1, Math.ceil((columns + 1) * fileAdvance * ratio));
      image.height = Math.ceil(fileLeading() * ratio);
      const drawing = image.getContext("2d")!;
      drawing.scale(ratio, ratio);
      let column = line.indent;
      for (const token of line.tokens) {
        const look = lookOf(token);
        drawing.font = `${look.slant} ${look.weight} ${fileSize}px ${family}`;
        drawing.fillStyle = look.colour;
        drawing.fillText(token.text, column * fileAdvance, fileSize * 1.2);
        column += token.text.length;
      }
      lineSprites.set(index, image);
      return image;
    }

    const measure = () => {
      const bounds = section.getBoundingClientRect();
      sectionTop = bounds.top + pageScroll.y;
      sectionHeight = section.offsetHeight;
    };
    const resize = () => {
      ratio = Math.min(2, window.devicePixelRatio || 1);
      width = canvas.offsetWidth;
      // A window height as the section has it, which a phone's address bar
      // does not change as it comes and goes.
      height = section.offsetHeight / SECTION_HEIGHTS;
      layer.size({ top: 0, bottom: section.offsetHeight }, width, ratio);
      canvas.width = Math.round(width * ratio);
      canvas.height = Math.round(layer.height * ratio);
      size = width < 640 ? 12 : FONT_SIZE;
      edge = width < 640 ? 28 : EDGE;
      context.font = `400 ${size}px ${family}`;
      advance = context.measureText("M").width;
      fileSize = width < 640 ? 9 : FILE_SIZE;
      fileAdvance = (advance / size) * fileSize;
      sprites = new Map();
      lineSprites.clear();
      measure();
    };

    // Smooth step from 0 to 1.
    const smooth = (x: number) => (x <= 0 ? 0 : x >= 1 ? 1 : x * x * (3 - 2 * x));

    // The surface near a point. `t` is how far from the point on the page (0
    // there, 1 where the strips lie flat), and everything at t is smooth(t)
    // of its size. A step along the text is that much shorter on the page
    // too, so the text between t and the flat part is the integral of
    // 1 / smooth(t); this is its inverse, text length to t, in a table.
    const textTo = (t: number) => -1 / (3 * t) + (2 / 9) * Math.log(t / (3 - 2 * t)) + 1 / 3;
    const FARTHEST = 0.1; // t where letters are too small to see
    const RECEDING = -textTo(FARTHEST); // the text's length up to there
    const recede = Float32Array.from({ length: 513 }, (_, index) => {
      const length = (index / 512) * RECEDING;
      let near = 1;
      let far = FARTHEST;
      for (let step = 0; step < 24; step += 1) {
        const t = (near + far) / 2;
        if (-textTo(t) < length) near = t;
        else far = t;
      }
      return (near + far) / 2;
    });
    const recededTo = (length: number) => {
      const at = (length / RECEDING) * 512;
      const below = Math.floor(at);
      return recede[below]! + (recede[Math.min(512, below + 1)]! - recede[below]!) * (at - below);
    };

    let near = false;
    const draw = () => {
      const started = performance.now();
      const scrolled = reduced ? 0 : (scroll - sectionTop) / height; // in window heights
      flow = CHARS_PER_WINDOW * scrolled;
      fileFlow = FILE_LINES_PER_WINDOW * scrolled;
      context.setTransform(ratio, 0, 0, ratio, 0, 0);
      layer.follow();
      context.clearRect(0, 0, width, layer.height);
      context.globalAlpha = 1;
      const top = -layer.top; // the section's, on the layer
      const linesY = ORDER.map((_, index) => top + height * LINES_TOP + index * size * LINE_GAP);
      const processorX = width * PROCESSOR_AT;
      const pointY = linesY[1];
      const lettersFrom = edge;
      const closesAt = width - edge;
      const fileTop = top + height * FILE_TOP;
      // All three strips open from one point and close into one. Where each
      // starts and stops lying flat is on one circle: the white ball's, scaled
      // up. So the middle strip's flat part starts before the outer two's and
      // ends after, by the circle's curve. (Never more than EMERGE of the
      // width from the point where the window is too narrow for that.)
      const arc = (width < 640 ? FLAT_ARC_PHONE : FLAT_ARC) * BALL * size;
      const closingOf = (y: number) => Math.max(
        size * 2,
        Math.min(width * EMERGE * 2, processorX - Math.sqrt(Math.max(0, arc * arc - (y - pointY) ** 2)) - lettersFrom),
      );
      const closing = closingOf(linesY[0]); // the outer strips'
      // Where the opening strips are LABEL_GAP apart (smooth, inverted).
      const labelGrown = LABEL_GAP / (size * LINE_GAP);
      const labelsEnd = lettersFrom + closing * (0.5 - Math.sin(Math.asin(1 - 2 * labelGrown) / 3));
      const stripsSeen = linesY[0] - size * 3 < layer.height && linesY[2] + size * 3 > 0;
      const processorOff = perfOff("processor");
      const fileOff = perfOff("file");
      const ballY = spaceBall.y - (sectionTop - scroll) + top; // on the layer
      const covered = Math.sqrt(Math.max(0, spaceBall.radius ** 2 - (processorX - spaceBall.x) ** 2));
      const onLine = Math.abs(ballY - pointY) < spaceBall.radius ? smooth(covered / (size * 3)) : 0; // the ball, 0 to 1

      // One letter on the surface, `length` of text into a point's receding
      // part. `side` is 1 for the point on the right, -1 for the left.
      const putReceding = (made: Sprite, length: number, side: 1 | -1, y: number, alpha = 1, closing = closingOf(y), from = lettersFrom) => {
        const t = recededTo(length / closing);
        const grown = smooth(t);
        const x = side > 0 ? closesAt - t * closing : from + t * closing;
        // The strip's slope here: how its height changes along the page.
        const slope = (-side * (y - pointY) * 6 * t * (1 - t)) / closing;
        context.globalAlpha = alpha * smooth(grown * 1.6);
        context.setTransform(
          ratio * grown, ratio * grown * slope,
          0, ratio * grown,
          ratio * x, ratio * (pointY + (y - pointY) * grown),
        );
        context.drawImage(made.image, -PAD - advance / 2, -made.base, made.width, made.height);
        context.setTransform(ratio, 0, 0, ratio, 0, 0);
        return x;
      };

      // The strips, up to a place on the page.
      const drawStrips = (until: number) => {
        if (until > processorX) {
          // The processor: one line across the three strips, labelled, and
          // not there where the ball covers it.
          context.strokeStyle = raw;
          context.lineWidth = 1;
          context.beginPath();
          const lineTop = linesY[0] - size * 2.2;
          const lineEnd = linesY[2] + size * 1.6;
          if (ballY - covered > lineTop) {
            context.moveTo(processorX + 0.5, lineTop);
            context.lineTo(processorX + 0.5, Math.min(lineEnd, ballY - covered));
          }
          if (ballY + covered < lineEnd) {
            context.moveTo(processorX + 0.5, Math.max(lineTop, ballY + covered));
            context.lineTo(processorX + 0.5, lineEnd);
          }
          context.stroke();
          const name = sprite("processor", raw, 10);
          put(name, processorX + PAD - name.width / 2, lineTop - size * 0.7);
        }
        for (let row = 0; row < ORDER.length; row += 1) {
          const name = ORDER[row];
          const strip = prepared[name];
          const y = linesY[row];
          const closing = closingOf(y);
          // Text position u: u grows to the right; the character at u is at
          // x = lettersFrom + (flow + u) * advance before the processor.
          const processorU = (processorX - lettersFrom) / advance - flow;

          {
            // The strip's own label, level with its strip where the three are
            // LABEL_GAP apart; its arrow runs into the strip's first letters.
            context.globalAlpha = 0.9;
            // Drawn large and shown small, so it stays sharp.
            const label = sprite(LABELS[name], raw, LABEL_SIZE * 2);
            context.drawImage(
              label.image,
              labelsEnd + PAD - label.width / 2,
              pointY + (y - pointY) * labelGrown + 0.3 * (LABEL_SIZE - size * labelGrown) - label.base / 2,
              label.width / 2,
              label.height / 2,
            );
            // Before the processor: raw characters, evenly spaced, grey. They go
            // in behind the ball; without it they fade as they close on the line.
            context.save();
            context.beginPath();
            context.rect(0, 0, processorX, layer.height);
            context.clip();
            context.beginPath();
            context.rect(0, 0, width, layer.height);
            context.arc(spaceBall.x, ballY, spaceBall.radius, 0, 2 * Math.PI);
            context.clip("evenodd");
            const flatFrom = lettersFrom + closing;
            // Where the labels end, all three strips are one size. The middle
            // one is ahead only from there on: it grows from that size to
            // lying flat over a shorter way (`run`, from where it would start).
            const outer = closingOf(linesY[0]);
            const atLabels = (labelsEnd - lettersFrom) / outer;
            const run = y === pointY ? (closing - atLabels * outer) / (1 - atLabels) : closing;
            const from = flatFrom - run;
            const firstU = Math.ceil((flatFrom - RECEDING * run - lettersFrom) / advance - flow);
            for (let u = firstU; u < processorU + 1; u += 1) {
              const x = lettersFrom + (flow + u) * advance;
              if (x > until) break;
              const at = ((u % strip.length) + strip.length) % strip.length;
              const token = strip.tokens[strip.tokenOf[at]];
              const ch = token.text[at - token.start];
              if (ch === " ") continue;
              const made = sprite(ch, raw, size);
              const back = flatFrom - (x + advance / 2);
              if (back > 0) {
                if (back >= RECEDING * run) continue;
                // Nothing shows behind the labels.
                const onPage = from + recededTo(back / run) * run;
                putReceding(made, back, -1, y, 0.85 * smooth((onPage - labelsEnd) / size), run, from);
              } else {
                context.globalAlpha = 0.85 * Math.max(onLine, smooth((processorX - x) / (width * RAW_FADE)));
                put(made, x, y);
              }
            }
            context.restore();
          }

          if (until <= processorX) continue;
          // After the processor: words, apart, moving at one even speed (faster
          // than the raw characters by the room the spaces take), receding
          // into the point on the right.
          const period = strip.length + strip.count;
          const spread = period / strip.length;
          const firstCycle = Math.floor(processorU / strip.length) - 1;
          const lastCycle = Math.floor((processorU * spread + (closesAt - closing + RECEDING * closing - processorX) / advance) / period) + 1;
          context.save();
          context.beginPath();
          context.rect(processorX + 1, 0, width, layer.height); // never before the line
          context.clip();
          for (let cycle = firstCycle; cycle <= lastCycle; cycle += 1) {
            for (const token of strip.tokens) {
              const x = processorX + (cycle * period + token.start + token.index - processorU * spread) * advance;
              const wide = token.text.length * advance;
              if (x + wide <= processorX) continue;
              const flatTo = closesAt - closing;
              if (x >= flatTo + RECEDING * closing) continue;
              const look = lookOf(token);
              if (x >= processorX + size * WORD_FADE && x + wide <= flatTo) {
                context.globalAlpha = 1;
                put(sprite(token.text, look.colour, size, look.weight, look.slant), x, y);
                continue;
              }
              // Letter by letter, so the word appears and bends with the surface.
              for (let letter = 0; letter < token.text.length; letter += 1) {
                const ch = token.text[letter];
                if (ch === " ") continue;
                const made = sprite(ch, look.colour, size, look.weight, look.slant);
                const on = x + (letter + 0.5) * advance - flatTo;
                if (on >= RECEDING * closing) break;
                const appeared = smooth((x + (letter + 0.5) * advance - processorX) / (size * WORD_FADE));
                if (on > 0) putReceding(made, on, 1, y, appeared);
                else {
                  context.globalAlpha = appeared;
                  put(made, x + letter * advance, y);
                }
              }
            }
          }
          context.restore();
        }
      };
      // The file: it comes from its horizon, fading in, scrolls down the
      // page, and fades at the section's end.
      const shown = new Set<number>();
      const drawFile = () => {
        const leading = fileLeading();
        const left = Math.max(EDGE / 4, (width - FILE_COLUMNS * fileAdvance) / 2);
        const fileEnd = top + sectionHeight;
        // The horizon: white far above it, light grey close above it, white at it.
        const greyFrom = fileTop - height * HORIZON_ABOVE;
        if (fileTop > 0 && greyFrom < layer.height) {
          const span = fileTop - greyFrom;
          const turn = 1 - HORIZON_EDGE / span;
          const grey = context.createLinearGradient(0, greyFrom, 0, fileTop);
          for (let stop = 0; stop <= 8; stop += 1) {
            const part = stop / 8;
            grey.addColorStop(part * turn, `rgb(${ink} / ${HORIZON_GREY * part ** 3})`);
            grey.addColorStop(turn + part * (1 - turn), `rgb(${ink} / ${HORIZON_GREY * (1 - smooth(part))})`);
          }
          context.globalAlpha = 1;
          context.fillStyle = grey;
          context.fillRect(0, greyFrom, width, span);
        }
        const first = Math.ceil(Math.max(0, -leading - fileTop) / leading - fileFlow);
        for (let line = first; ; line += 1) {
          const y = fileTop + (line + fileFlow) * leading;
          if (y > layer.height || y > fileEnd) break;
          const index = ((line % processorFile.length) + processorFile.length) % processorFile.length;
          if (processorFile[index].tokens.length === 0) continue;
          const alpha = smooth((y - fileTop) / (height * FILE_OPEN)) * smooth((fileEnd - y) / (height * FILE_FADE));
          if (alpha < 0.01) continue;
          const image = lineSprite(index);
          shown.add(index);
          context.globalAlpha = alpha;
          context.drawImage(image, left, y, image.width / ratio, image.height / ratio);
        }
      };
      if (stripsSeen && !processorOff) drawStrips(width);
      if (!fileOff) drawFile();

      for (const index of lineSprites.keys()) if (!shown.has(index)) lineSprites.delete(index);
      context.globalAlpha = 1;
      if (scriptTimes.length >= 240) scriptTimes.shift();
      scriptTimes.push(performance.now() - started);
    };
    // How far into the file the window is: the song nearly stills there.
    const presence = () => {
      const middle = scroll + height / 2 - (sectionTop + height * LINES_TOP);
      return Math.max(0, Math.min(1, middle / (height * 0.8)));
    };

    // The processor has no clock of its own. Only the scroll and the
    // moving white aperture can change its pixels between layout updates.
    let lastScroll = NaN;
    let lastY = NaN;
    let lastRadius = NaN;
    let frame = 0;
    const loop = () => {
      frame = 0;
      if (!near || document.hidden) return;
      if (scroll !== lastScroll || spaceBall.y !== lastY || spaceBall.radius !== lastRadius) {
        draw();
        lastScroll = scroll;
        lastY = spaceBall.y;
        lastRadius = spaceBall.radius;
      }
      if (!reduced) run();
    };
    const run = () => {
      if (!frame && near && !document.hidden) frame = perfFrame("processor+file+layer/frame", loop);
    };
    const onScroll = () => {
      scroll = pageScroll.y;
      if (near) soundManager?.setLayerPresence?.("cosmos", presence());
      if (near && layer.follow()) draw();
    };
    const observer = new IntersectionObserver(([entry]) => {
      near = entry?.isIntersecting ?? false;
      soundManager?.setLayerPresence?.("cosmos", near ? presence() : 0);
      if (near) {
        measure();
        lastScroll = NaN;
        run();
      }
    }, { root: pageScroll.root });
    if (document.documentElement.hasAttribute("data-range-local-preview")) {
      (window as unknown as { __processor?: unknown }).__processor = { scriptTimes: () => scriptTimes.slice() };
    }
    const settle = () => {
      resize();
      draw();
    };
    const onResize = () => {
      // A phone's address bar coming or going changes nothing here.
      if (width === canvas.offsetWidth && sectionHeight === section.offsetHeight && ratio === Math.min(2, window.devicePixelRatio || 1)) {
        if (layer.follow()) draw();
      } else settle();
    };
    resize();
    draw();
    observer.observe(section);
    const sizes = new ResizeObserver(() => {
      onResize(); // the layer's own width, which is settled only after the page is
      measure();
    });
    sizes.observe(document.body);
    sizes.observe(section);
    sizes.observe(canvas);
    const unfollowScroll = pageScroll.subscribe(timed("processor+file/scroll", onScroll));
    document.addEventListener("visibilitychange", run);
    window.addEventListener("resize", onResize);
    void document.fonts?.ready.then(settle);
    return () => {
      observer.disconnect();
      sizes.disconnect();
      unfollowScroll();
      document.removeEventListener("visibilitychange", run);
      window.removeEventListener("resize", onResize);
      if (frame) cancelAnimationFrame(frame);
      soundManager?.setLayerPresence?.("cosmos", 0);
    };
  });
</script>

<!-- The strips and the file below them, drawn on a layer lying in the page. -->
<section class="processor" data-perf-section="processor" bind:this={section} {@attach places?.at("processor")} aria-label="The three strips as raw characters, through the processor, into one file of Range">
  <canvas class="processorLayer" bind:this={canvas} aria-hidden="true" data-perf="layer"></canvas>
</section>

<style>
  .processor {
    width: 100%;
    position: relative;
    height: 267vh;
  }

  .processorLayer {
    position: absolute;
    top: 0;
    left: 50%;
    z-index: 1;
    width: 100vw;
    will-change: transform;
    pointer-events: none;
  }
</style>
