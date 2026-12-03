<script lang="ts">
  // A ball of space that lives on the page: a round hole in the white, with
  // the sky behind it. The stars stay still in the window; the hole moves.
  //
  // What it crosses turns light exactly at its edge: one layer inverts the
  // page under the ball (keeping hues), a second adds the sky to it. Both are
  // cut by the same outline.
  //
  // Where it wants to be depends on where the reader is:
  //   the opening    large, on a slow orbit through the title
  //   the page       small, in a margin, changing sides now and then
  //   the collapse   small, in from the left: the first of three dots on a line
  //                  that is not drawn. The focal dot is the second; once that
  //                  is in the middle of the window, the third, the smallest,
  //                  comes down the line from beyond the right edge and lands,
  //                  as much smaller and nearer again. As the ball goes on and
  //                  grows, it takes off across the left edge
  //   Thing          round its code, which turns white inside it
  //   clamp          on its name, along its generics, then round its members
  //   the whirlpool  onto the nearest of its threads, and down it, round and
  //                  round, faster and smaller, until it is a dot in the centre
  //   after it       out of that dot it grows past the window's edges: the statement is in space
  //   the processor  it stays that large, and space ends at the horizon the file
  //                  comes from. The processor is a white ball in it: a round
  //                  hole in space, with the page behind it (Processor.svelte)
  // The rhythm is heard from where it is, left to right (audio/space-pan.ts).
  // It gets there in its own time, on a spring that never overshoots. It is
  // always a circle: its middle and its one radius are all there is to it.
  import { onMount } from "svelte";
  import { frame as perfFrame } from "$lib/local-perf";
  import { armPoint, PITCH } from "$lib/black-hole/path";
  import { setSpacePan, spaceBall } from "$lib/space-ball";
  import SkyShader from "$lib/components/SkyShader.svelte";

  // Tunables. Radii are in the window's smaller side, unless said otherwise.
  const OPENING_RADIUS = 0.33;
  const ORBIT_SECONDS = 70;
  const ORBIT_START = 0.9; // radians: right of the title, cutting through it
  const SMALL_RADIUS = 0.1;
  const SIDE_EVERY = 2.4; // window heights of scroll between changes of side
  const CLAMP_ROOM = 1.2; // its radius on clamp's parts, in their half diagonals
  const FOCAL_DOT = 7; // px: the focal dot's radius (HeldPoint)
  const BALL_DOT = 12; // the ball's, in line with it
  const LINE_LENGTH = 300; // px from the ball to the focal dot (less on narrow windows)
  const LINE_TILT = -0.2; // radians: the line rises to the right
  const RATIO = FOCAL_DOT / BALL_DOT; // from each dot to the next: sizes and distances
  const THING_ROOM = 1.3; // its radius round Thing, in half diagonals of the code
  // The processor's strips (Processor.svelte): where the middle one is, and
  // the ball's radius among them, in their font sizes.
  const STRIPS_AT = 0.22; // window heights below the section's top,
  const STRIPS_BELOW = 3.4; // and this many font sizes more
  const STRIPS_BALL = 5.4; // the white ball's radius: covers the processor's line, end to end
  const HORIZON_AT = 0.57; // the horizon: window heights below the section's top
  const FALL_FROM = 0.2; // the fall starts with clamp's first line this far down the window,
  const FALL_TO = 0.5; // and ends with the whirlpool's centre this far down it
  const FALL_TURNS = 1.6; // how often it goes round in the last of it, from one plane radius in
  const FALL_PULL = 2.2; // over 1: slow at first, then faster and faster
  const FALL_DOT = 9; // px: its radius in the centre
  const FALL_STIFFNESS = 160; // it keeps to the thread,
  const FALL_EASE = 3.5; // and follows the reader along it (per second)
  const STIFFNESS = 11; // the spring: how eager it is to get there (damped just enough never to overshoot)

  let invert: HTMLElement;
  let sky: HTMLElement;
  let sheet: HTMLElement;
  let third: HTMLElement;

  const mix = (a: number, b: number, t: number) => a + (b - a) * t;
  const ease = (from: number, to: number, value: number) => {
    const t = Math.max(0, Math.min(1, (value - from) / (to - from)));
    return t * t * t * (t * (t * 6 - 15) + 10);
  };

  onMount(() => {
    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)");
    const page = document.querySelector("range-essay-page")!;
    const hole = page.querySelector("[data-space-ball='hole']");
    const focal = page.querySelector(".heldPoint .point");
    const code = page.querySelector(".thing > div");
    const clamp = page.querySelector("[data-now='function'] .codePiece");
    const processor = page.querySelector<HTMLElement>(".processor");
    const statement = page.querySelector("[data-space-ball='statement']");
    let width = 1;
    let height = 1;
    let holeAt = Infinity; // page y of their middles
    let statementAt = Infinity;
    let focalAt = Infinity;
    const thing = { x: 0, at: Infinity, radius: 1 }; // the code's own letters, not their box
    // Clamp's stops, down the page: x, page y, radius.
    type Stop = { x: number; at: number; radius: number };
    let stops: Stop[] = [];
    const strips = { at: Infinity, font: 18, horizon: Infinity };
    let line = LINE_LENGTH;
    // The fall: between which scrolls, down which arm, from which angle to
    // which, and the size it starts with.
    const fall = { from: Infinity, to: Infinity, arm: 0, start: 0, end: 0, size: 0 };

    const middle = (element: Element | null) => {
      if (!element) return Infinity;
      const bounds = element.getBoundingClientRect();
      return bounds.top + window.scrollY + bounds.height / 2;
    };
    // The box round some elements' own letters: its middle and half diagonal.
    const lettersOf = (elements: Element[]) => {
      const range = document.createRange();
      let [left, top, right, bottom] = [Infinity, Infinity, -Infinity, -Infinity];
      for (const element of elements) {
        const letters = document.createTreeWalker(element, NodeFilter.SHOW_TEXT);
        while (letters.nextNode()) {
          if (!letters.currentNode.textContent?.trim()) continue;
          range.selectNodeContents(letters.currentNode);
          const box = range.getBoundingClientRect();
          if (box.width < 2) continue;
          left = Math.min(left, box.left);
          top = Math.min(top, box.top);
          right = Math.max(right, box.right);
          bottom = Math.max(bottom, box.bottom);
        }
      }
      if (right <= left) return undefined;
      return { x: (left + right) / 2, at: (top + bottom) / 2 + window.scrollY, left, right, half: Math.hypot(right - left, bottom - top) / 2 };
    };
    // On the name; at the generics' start and their end; round the members.
    const clampStops = (piece: Element): Stop[] => {
      const [head, ...rest] = [...piece.querySelectorAll(".codeLine")];
      if (!head) return [];
      const tokens = [...head.querySelectorAll("span")].filter((token) => !token.querySelector("span") && token.textContent?.trim());
      const from = tokens.findIndex((token) => token.textContent!.includes("<"));
      const to = tokens.findIndex((token) => token.textContent!.includes(">"));
      const name = lettersOf(tokens.slice(0, from));
      const generics = lettersOf(tokens.slice(from, to + 1));
      const members = lettersOf(rest.filter((line) => line.textContent?.trim().startsWith("let ")));
      if (from < 1 || to < from || !name || !generics || !members) return [];
      const radius = name.half * CLAMP_ROOM;
      return [
        { x: name.x, at: name.at, radius },
        { x: Math.min(generics.left + radius * 0.8, generics.x), at: generics.at, radius },
        { x: Math.max(generics.right - radius * 0.8, generics.x), at: generics.at, radius },
        { x: members.x, at: members.at, radius: members.half * CLAMP_ROOM },
      ];
    };
    const measure = () => {
      width = document.documentElement.clientWidth;
      height = window.innerHeight;
      holeAt = middle(hole);
      statementAt = middle(statement);
      focalAt = middle(focal);
      const thingBox = code && lettersOf([code]);
      if (thingBox) {
        thing.x = thingBox.x;
        thing.at = thingBox.at;
        thing.radius = thingBox.half * THING_ROOM;
      }
      stops = clamp ? clampStops(clamp) : [];
      const last = stops.at(-1) ?? { x: width * 0.25, at: holeAt - 0.9 * height, radius: 60 };
      fall.from = stops.length ? stops[0]!.at - FALL_FROM * height : holeAt - 1.3 * height;
      fall.to = Math.max(fall.from + 0.4 * height, holeAt - FALL_TO * height);
      fall.size = Math.log(last.radius);
      fall.end = FALL_TURNS * 2 * Math.PI;
      let nearest = Infinity;
      for (let arm = 0; arm < 3; arm += 1) {
        for (let angle = -5; angle < 2; angle += 0.02) {
          const point = armPoint(arm, angle, width, height);
          const away = Math.hypot(width / 2 + point.x - last.x, holeAt + point.y - last.at);
          if (away < nearest) [nearest, fall.arm, fall.start] = [away, arm, angle];
        }
      }
      line = Math.min(LINE_LENGTH, width * 0.4);
      if (Number.isFinite(focalAt)) {
        const x = width / 2 + line * RATIO * Math.cos(LINE_TILT);
        const away = width + 2 * FOCAL_DOT - x; // to just beyond the right edge
        sheet.style.top = `${focalAt - height / 2}px`;
        third.style.left = `${x}px`;
        third.style.top = `calc(50% + ${line * RATIO * Math.sin(LINE_TILT)}px)`;
        const across = -x - 2 * FOCAL_DOT; // and to just beyond the left one
        third.style.setProperty("--off", `${across}px 0px`);
        third.style.setProperty("--away", `${away}px ${away * Math.tan(LINE_TILT)}px`);
      }
      if (processor) {
        const bounds = processor.getBoundingClientRect();
        strips.font = width < 640 ? 12 : 18;
        strips.horizon = bounds.top + window.scrollY + (bounds.height / 2.67) * HORIZON_AT;
        strips.at = bounds.top + window.scrollY + (bounds.height / 2.67) * STRIPS_AT + strips.font * (STRIPS_BELOW - 0.33); // its letters' middle
      }
    };

    // Where it wants to be: x, y (window px), the logarithm of its radius (so
    // growth looks even at any size), and how firmly it is fixed to the page.
    const wish = { x: 0, y: 0, size: 0, hold: 0, stiffness: STIFFNESS };
    let fallen = 0; // how far down the thread it is, 0 to 1
    const fallenAt = (scroll: number) => Math.max(0, Math.min(1, (scroll - fall.from) / (fall.to - fall.from))) || 0;
    function choose(seconds: number, scroll: number) {
      const unit = Math.min(width, height);
      const turn = ORBIT_START + (seconds * 2 * Math.PI) / ORBIT_SECONDS;

      const focus = focalAt - scroll - height / 2; // how far the focal dot is below the middle
      const leaving = ease(-0.65 * height, -0.25 * height, focus);

      // In a margin: mostly at one side, then across; at the left, and
      // already small, by the time the focal dot comes.
      const swing = Math.cos((scroll / (SIDE_EVERY * height)) * Math.PI);
      const side = mix(Math.tanh(swing * 5) / Math.tanh(5), -1, ease(1.9 * height, 1.2 * height, focus) * leaving);
      const small = Math.max(30, SMALL_RADIUS * unit);
      const margin = Math.max(small * 0.15, Math.min((width - 820) / 4, small * 1.9));
      wish.x = width / 2 + side * (width / 2 - margin);
      wish.y = height * (0.5 + 0.17 * Math.sin(turn * 2.3));
      wish.size = mix(Math.log(small), Math.log(BALL_DOT), ease(1.5 * height, 0.9 * height, focus) * leaving);
      wish.hold = 0;
      wish.stiffness = STIFFNESS;

      // The collapse: the first of the three dots.
      const lined = ease(0.95 * height, 0.3 * height, focus) * leaving;
      if (lined > 0) {
        wish.x = mix(wish.x, width / 2 - line * Math.cos(LINE_TILT), lined);
        wish.y = mix(wish.y, focalAt - scroll - line * Math.sin(LINE_TILT), lined);
        wish.hold = lined;
      }

      // Thing, while it is in the middle of the window.
      const off = thing.at - scroll - height / 2;
      const round = ease(0.6 * height, 0.15 * height, off) * ease(-0.6 * height, -0.15 * height, off);
      if (round > 0) {
        wish.x = mix(wish.x, thing.x, round);
        wish.y = mix(wish.y, thing.at - scroll, round);
        wish.size = mix(wish.size, Math.log(thing.radius), round);
        wish.hold = mix(wish.hold, 1, round);
      }

      // Clamp, part by part, as its first line goes up the window.
      if (stops.length) {
        const level = (stops[0]!.at - scroll) / height;
        const on = ease(0.95, 0.72, level) * ease(0.02, 0.14, level);
        if (on > 0) {
          const steps = [ease(0.62, 0.55, level), ease(0.55, 0.36, level), ease(0.36, 0.28, level)];
          let { x, at, radius } = stops[0]!;
          let size = Math.log(radius);
          steps.forEach((step, index) => {
            const next = stops[index + 1]!;
            x = mix(x, next.x, step);
            at = mix(at, next.at, step);
            size = mix(size, Math.log(next.radius), step);
          });
          wish.x = mix(wish.x, x, on);
          wish.y = mix(wish.y, at - scroll, on);
          wish.size = mix(wish.size, size, on);
          wish.hold = mix(wish.hold, 1, on);
        }
      }

      // The opening.
      const opening = 1 - ease(0, 0.95 * height, scroll);
      if (opening > 0) {
        const along = Math.cos(turn) * width * 0.46;
        const across = Math.sin(turn) * height * 0.17;
        wish.x = mix(wish.x, width / 2 + along, opening);
        wish.y = mix(wish.y, height / 2 + across - along * 0.08, opening);
        wish.size = mix(wish.size, Math.log(OPENING_RADIUS * Math.min(height, width * 1.25)), opening);
      }

      // Down the whirlpool's thread into its centre, then out past the window,
      // to stay.
      const falling = ease(fall.from, fall.from + 0.18 * height, scroll);
      if (falling > 0) {
        const angle = mix(fall.start, fall.end, fallen ** FALL_PULL);
        const point = armPoint(fall.arm, angle, width, height);
        const swallowed = 1 - ease(0.8, 1, fallen); // the thread itself never gets there
        const left = Math.exp(-PITCH * (angle - fall.start)); // of the way in
        const grown = ease(holeAt - height * 0.42, statementAt - height * 0.8, scroll);
        const beyond = Math.hypot(width, height) * 0.56;
        const x = width / 2 + point.x * swallowed;
        const y = mix(holeAt - scroll + point.y * swallowed, height / 2, grown);
        const size = mix(mix(Math.log(FALL_DOT), fall.size, left ** 0.4), Math.log(beyond), grown);
        wish.x = mix(wish.x, x, falling);
        wish.y = mix(wish.y, y, falling);
        wish.size = mix(wish.size, size, falling);
        wish.hold = mix(wish.hold, 1 - grown, falling);
        wish.stiffness = mix(STIFFNESS, FALL_STIFFNESS, falling * (1 - ease(0, 0.1, grown)));
      }
    }

    // Where it is, and how fast it is going.
    const ball = { x: 0, y: 0, size: 0, vx: 0, vy: 0, vsize: 0 };
    let lastScroll = 0;
    function step(seconds: number) {
      const damping = 2 * Math.sqrt(wish.stiffness);
      ball.vx += (wish.stiffness * (wish.x - ball.x) - damping * ball.vx) * seconds;
      ball.vy += (wish.stiffness * (wish.y - ball.y) - damping * ball.vy) * seconds;
      ball.vsize += (wish.stiffness * (wish.size - ball.size) - damping * ball.vsize) * seconds;
      ball.x += ball.vx * seconds;
      ball.y += ball.vy * seconds;
      ball.size += ball.vsize * seconds;
    }
    // `focus`: how far the focal dot is below the middle of the window.
    const placeThird = (focus: number) => {
      third.classList.toggle("there", focus < 0.04 * height);
      third.classList.toggle("gone", focus < -0.18 * height);
    };
    const n = (value: number) => value.toFixed(2);
    function place(scroll: number) {
      const radius = Math.exp(ball.size);
      const horizon = strips.horizon - scroll;
      // The ball, down to the horizon.
      const down = horizon - ball.y;
      let outline = "M0 0";
      if (down >= radius) {
        outline = `M${n(ball.x - radius)} ${n(ball.y)}a${n(radius)} ${n(radius)} 0 1 1 ${n(2 * radius)} 0a${n(radius)} ${n(radius)} 0 1 1 ${n(-2 * radius)} 0Z`;
      } else if (down > -radius && horizon > 0) {
        const half = Math.sqrt(radius * radius - down * down);
        outline = `M${n(ball.x - half)} ${n(horizon)}A${n(radius)} ${n(radius)} 0 ${down > 0 ? 1 : 0} 1 ${n(ball.x + half)} ${n(horizon)}Z`;
      }
      // Less the white ball on the processor, which lies in the page: as much
      // of it as has space all round it.
      const level = strips.at - scroll;
      const inside = Math.min(radius - Math.hypot(width / 2 - ball.x, level - ball.y), horizon - level);
      const white = Math.max(0, Math.min(strips.font * STRIPS_BALL, inside)) || 0;
      if (white > 0) {
        outline += `M${n(width / 2 - white)} ${n(level)}a${n(white)} ${n(white)} 0 1 1 ${n(2 * white)} 0a${n(white)} ${n(white)} 0 1 1 ${n(-2 * white)} 0Z`;
      }
      invert.style.clipPath = sky.style.clipPath = `path(evenodd, "${outline}")`;
      spaceBall.x = width / 2;
      spaceBall.y = level;
      spaceBall.radius = white;
    }

    const started = performance.now();
    let last = started;
    let frame = 0;
    const settle = () => {
      lastScroll = window.scrollY;
      fallen = fallenAt(lastScroll);
      choose((performance.now() - started) / 1000, lastScroll);
      Object.assign(ball, { x: wish.x, y: wish.y, size: wish.size, vx: 0, vy: 0, vsize: 0 });
    };
    // Reduced motion: it stays in the opening, part of the page.
    const still = () => {
      choose(0, 0);
      Object.assign(ball, { x: wish.x, y: wish.y - window.scrollY, size: wish.size, vx: 0, vy: 0, vsize: 0 });
      place(window.scrollY);
      placeThird(focalAt - window.scrollY - height / 2);
    };
    const loop = (now: number) => {
      frame = perfFrame("ball+layer/frame", loop);
      const elapsed = Math.max(0, Math.min(0.1, (now - last) / 1000));
      last = now;
      const scroll = window.scrollY;
      fallen += (fallenAt(scroll) - fallen) * (1 - Math.exp(-FALL_EASE * elapsed));
      choose((now - started) / 1000, scroll);
      // Fixed to the whirlpool, it is carried along with the page.
      ball.y -= (scroll - lastScroll) * wish.hold;
      lastScroll = scroll;
      const steps = Math.max(1, Math.ceil(elapsed / 0.008));
      for (let i = 0; i < steps; i += 1) step(elapsed / steps);
      place(scroll);
      setSpacePan((ball.x / width) * 2 - 1);
      placeThird(focalAt - scroll - height / 2);
    };
    const start = () => {
      cancelAnimationFrame(frame);
      frame = 0;
      measure();
      if (reduced.matches) {
        still();
        setSpacePan(0);
      } else {
        settle();
        place(window.scrollY);
        last = performance.now();
        frame = perfFrame("ball+layer/frame", loop);
      }
      invert.style.visibility = sky.style.visibility = "visible";
    };
    const onScroll = () => {
      if (reduced.matches) still();
    };
    const remeasure = () => {
      measure();
      if (reduced.matches) still();
    };

    start();
    const observer = new ResizeObserver(remeasure);
    observer.observe(page);
    window.addEventListener("resize", remeasure);
    window.addEventListener("scroll", onScroll, { passive: true });
    reduced.addEventListener("change", start);
    return () => {
      spaceBall.radius = 0;
      setSpacePan(0);
      cancelAnimationFrame(frame);
      observer.disconnect();
      window.removeEventListener("resize", remeasure);
      window.removeEventListener("scroll", onScroll);
      reduced.removeEventListener("change", start);
    };
  });
</script>

<div class="sheet" aria-hidden="true" bind:this={sheet}>
  <span class="third" style:--size={`${2 * FOCAL_DOT * RATIO}px`} bind:this={third}></span>
</div>
<div class="spaceBall invert" aria-hidden="true" bind:this={invert}></div>
<div class="spaceBall sky" aria-hidden="true" data-perf="ball" bind:this={sky}>
  <SkyShader viewportLayer />
</div>

<style>
  /* The third dot's place in the page, as wide as the window: it waits
     beyond the right edge without widening the page. */
  .sheet {
    position: absolute;
    left: 0;
    width: 100%;
    height: 100vh;
    overflow: clip;
    pointer-events: none;
  }

  .third {
    position: absolute;
    width: var(--size);
    height: var(--size);
    margin: calc(var(--size) / -2);
    border-radius: 50%;
    background: var(--ink);
    translate: var(--away, 100vw);
    transition: translate 700ms cubic-bezier(0.6, 0, 0.9, 0.4); /* taking off again */
  }

  .third:global(.there) {
    translate: 0 0;
    transition: translate 1500ms cubic-bezier(0.12, 0.8, 0.2, 1); /* landing */
  }

  .third:global(.there.gone) {
    translate: var(--off);
    transition: translate 1100ms cubic-bezier(0.6, 0, 0.9, 0.5);
  }

  @media (prefers-reduced-motion: reduce) {
    .third,
    .third:global(.there),
    .third:global(.there.gone) {
      transition: none;
    }
  }

  .spaceBall {
    position: fixed;
    z-index: 45; /* over the page and its chip, under the local key panel */
    inset: 0;
    visibility: hidden; /* until it is placed */
    pointer-events: none;
  }

  .invert {
    -webkit-backdrop-filter: invert(1) hue-rotate(180deg) brightness(1.3);
    backdrop-filter: invert(1) hue-rotate(180deg) brightness(1.3);
  }

  .sky {
    mix-blend-mode: screen;
  }

  /* The opening is a window of white for it to cross, the title in the middle. */
  :global(range-essay-page:has([data-space-ball]) .articleHeader) {
    min-height: calc(100svh - 118px);
    padding-block: 0 118px;
    align-items: center;
    border-bottom: 0;
  }
</style>
