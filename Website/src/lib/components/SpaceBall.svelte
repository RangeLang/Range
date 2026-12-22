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
  //   the collapse   small, the first of three dots on a line that is not drawn:
  //                  level, all three the same size, evenly apart.
  //                  The focal dot, the second, stays still. The third
  //                  is the ball's mirror image in it: they come in
  //                  from opposite sides, land together as the focal dot gets
  //                  to the middle of the window, and leave together
  //   Thing          round its code, which turns white inside it
  //   the whirlpool  small, round clamp's name while clamp goes by, then onto the
  //                  thread of it that passes there, down it, round and round,
  //                  faster and faster, and larger again as the hole in the centre
  //   after it       from there it grows past the window's edges: the statement is in space
  //   the macro      it stays that large
  //   the end        a mask: once the last text has left the middle of the
  //                  window, a round hole opens there in space and grows past
  //                  the window's edges, and space is gone. Get Range is in
  //                  that middle already, seen only through the hole
  //                  (TryRange.svelte, by --space-reveal). The song zooms out
  //                  from the macro's code to there
  // The rhythm is heard from where it is, left to right (audio/space-pan.ts).
  // It gets there in its own time, on a spring that never overshoots. It is
  // always a circle: its middle and its one radius are all there is to it.
  import { onMount } from "svelte";
  import { frame as perfFrame } from "$lib/local-perf";
  import { pageScroll } from "sveltely";
  import { armPoint } from "$lib/black-hole/path";
  import { setSpacePan, spaceBall, spaceCircle } from "$lib/space-ball";
  import SkyShader from "$lib/components/SkyShader.svelte";
  import { getIntroduction } from "$lib/intro/introduction";

  // Tunables. Radii are in the window's smaller side, unless said otherwise.
  const OPENING_RADIUS = 0.33;
  const ORBIT_SECONDS = 70;
  const ORBIT_START = 0.9; // radians: right of the title, cutting through it
  const SMALL_RADIUS = 0.1;
  const SIDE_EVERY = 2.4; // window heights of scroll between changes of side
  const CLAMP_ROOM = 1.25; // its radius on clamp's name, in the name's half diagonals: small, just round it
  const CLAMP_FROM = 0.7; // it is there from when the name is this far down the window
  const THREAD_RADIUS = 0.045; // its radius on the thread, between clamp and the centre
  const DOT = 7; // px: the radius of all three dots on the line (the focal one is HeldPoint's)
  const LINE_LENGTH = 300; // px from each outer dot to the focal dot (less in small windows)
  const THING_ROOM = 1.3; // its radius round Thing, in half diagonals of the name
  const PAIRS_ROOM = 1.3; // and at least this far out from the middle of the name and its brackets, in their half width
  // The processor's strips (Processor.svelte): where the middle one is, and
  // the ball's radius among them, in their font sizes.
  const STRIPS_AT = 0.22; // window heights below the section's top,
  const STRIPS_BELOW = 3.4; // and this many font sizes more
  const STRIPS_BALL = 5.4; // the white ball's radius: covers the processor's line, end to end
  const HORIZON_AT = 0.57; // the horizon: window heights below the section's top
  const FALL_TO = 0.5; // the fall ends with the whirlpool's centre this far down it
  const FALL_TURNS = 1.6; // how often it goes round in the last of it, from one plane radius in
  const FALL_PULL = 2.2; // over 1: slow at first, then faster and faster
  const HOLE_RADIUS = 0.15; // its radius in the centre
  const FALL_STIFFNESS = 160; // it keeps to the thread,
  const FALL_EASE = 12; // and follows the reader along it (per second): it stops when they do
  const FALL_STAYS = 0.4; // this much of the fall it stays on clamp's name
  const OPEN_AFTER = 0.35; // the hole has opened past the window this many window heights after Get Range's screen is the window
  const OPEN_NATIVE = 0.5; // the same on native scroll, where it only starts opening then
  const OPEN_PULL = 1.2; // over 1: the hole opens slowly at first
  const SPACE = "#080b16"; // the sky's own dark (SkyShader's field), behind the page
  const BLEED = 140; // px: how far past the window's top and bottom a phone shows the page, under its bars
  const STIFFNESS = 11; // the spring: how eager it is to get there (damped just enough never to overshoot)

  let invert: HTMLElement;

  let topTint: HTMLDivElement;

  let bottomTint: HTMLDivElement;
  let sky: HTMLElement;
  let sheet: HTMLElement;
  let third: HTMLElement;

  // The part of the window space shows in, with room to spare for where the
  // ball is a frame later: the sky draws no more of itself than this.
  const SEEN_ROOM = 96; // px
  const seen = { left: 0, top: 0, right: 0, bottom: 0 };

  const mix = (a: number, b: number, t: number) => a + (b - a) * t;
  const ease = (from: number, to: number, value: number) => {
    const t = Math.max(0, Math.min(1, (value - from) / (to - from)));
    return t * t * t * (t * (t * 6 - 15) + 10);
  };

  const introduction = getIntroduction();
  const places = introduction?.places;
  const song = introduction?.song;

  onMount(() => {
    // The bars' strips are fixed to the window itself: in the body, not in
    // the scrolled page, whose box they would be fixed to.
    document.body.append(topTint, bottomTint);
    const reduced = window.matchMedia("(prefers-reduced-motion: reduce)");
    // What it passes, where the introduction placed them.
    const hole = places?.get("hole");
    // The page they are in, which it remeasures when it changes size.
    const page = hole?.closest("range-essay-page");
    const focal = places?.get("dot");
    const code = places?.get("thing");
    const pairs = places?.get("thingPairs");
    const color = places?.get("constructToday");
    const clamp = places?.get("functionToday")?.querySelector(".codePiece");
    const processor = places?.get("processor");
    // The last thing in space: the macro's code.
    const lastText = places?.get("macroExample");
    const lastCode = lastText;
    const download = places?.get("download");
    const downloadPin = places?.get("downloadPin");
    const cut = [...(downloadPin?.querySelectorAll<HTMLElement>("[data-space-cut]") ?? [])];
    const statement = places?.get("understand");
    let width = 1;
    let height = 1;
    let holeAt = Infinity; // page y of their middles
    let statementAt = Infinity;
    let focalAt = Infinity;
    let colorAt = Infinity;
    const thing = { x: 0, at: Infinity, radius: 1 }; // the code's own letters, not their box
    const strips = { at: Infinity, font: 18, horizon: Infinity };
    // The end, in scroll: the hole opens from `from` to `to`; the zoom out is heard from `heard`.
    const closing = { from: Infinity, to: Infinity, heard: Infinity };
    let line = LINE_LENGTH;
    let mirror = 1; // the third dot's way across, in the ball's
    const smallOf = () => Math.max(30, SMALL_RADIUS * Math.min(width, height));
    const marginOf = (small: number) => Math.max(small * 0.15, Math.min((width - 820) / 4, small * 1.9));
    // The fall: between which scrolls, down which arm, from which angle to
    // which, and the size it starts with.
    const fall = { from: Infinity, to: Infinity, arm: 0, start: 0, end: 0, size: 0, x: 0, at: 0 };

    const middle = (element: Element | null | undefined) => {
      if (!element) return Infinity;
      const bounds = element.getBoundingClientRect();
      return bounds.top + pageScroll.y + bounds.height / 2;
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
      return { x: (left + right) / 2, at: (top + bottom) / 2 + pageScroll.y, tall: bottom - top, half: Math.hypot(right - left, bottom - top) / 2 };
    };
    const measure = () => {
      width = document.documentElement.clientWidth;
      // The choreography follows the same stable stage as the essay.
      height = native ? sheet.offsetHeight : window.innerHeight;
      holeAt = middle(hole);
      statementAt = middle(statement);
      focalAt = middle(focal);
      colorAt = middle(color);
      const thingBox = code && lettersOf([code]);
      if (thingBox) {
        thing.x = thingBox.x;
        thing.at = thingBox.at;
        // Round the name and the room for the brackets after it, together.
        const both = pairs?.parentElement?.getBoundingClientRect();
        if (both) thing.x = both.left + both.width / 2;
        thing.radius = Math.max(thingBox.half * THING_ROOM, both ? (both.width / 2) * PAIRS_ROOM : 0);
      }
      const unit = Math.min(width, height);
      // Clamp's name: what its first line says before the generics.
      const tokens = clamp ? [...(clamp.querySelector(".codeLine")?.querySelectorAll("span") ?? [])].filter((token) => !token.querySelector("span") && token.textContent?.trim()) : [];
      const generics = tokens.findIndex((token) => token.textContent!.includes("<"));
      const letters = lettersOf(generics > 0 ? tokens.slice(0, generics) : clamp ? [clamp] : []);
      const last = letters
        ? { x: letters.x, at: letters.at, radius: Math.max(24, Math.min(0.1 * unit, letters.half * CLAMP_ROOM)) }
        : { x: width * 0.25, at: holeAt - 0.9 * height, radius: 0.16 * unit };
      fall.from = last.at - CLAMP_FROM * height;
      fall.to = Math.max(fall.from + 0.4 * height, holeAt - FALL_TO * height);
      fall.size = Math.log(last.radius);
      fall.x = last.x;
      fall.at = last.at;
      fall.end = FALL_TURNS * 2 * Math.PI;
      let nearest = Infinity;
      for (let arm = 0; arm < 3; arm += 1) {
        for (let angle = -5; angle < 2; angle += 0.02) {
          const point = armPoint(arm, angle, width, height);
          const away = Math.hypot(width / 2 + point.x - last.x, holeAt + point.y - last.at);
          if (away < nearest) [nearest, fall.arm, fall.start] = [away, arm, angle];
        }
      }
      line = Math.min(LINE_LENGTH, width * 0.4, height * 0.4);
      if (Number.isFinite(focalAt)) {
        const x = width / 2 + line;
        // From the page's top, wherever the box it is placed in starts.
        sheet.style.top = "0";
        sheet.style.top = `${focalAt - height / 2 - (sheet.getBoundingClientRect().top + pageScroll.y)}px`;
        third.style.left = `${x}px`;
        if (!native) sheet.style.height = `${height}px`;
        third.style.top = `${height / 2}px`;
        // Across, it goes as much further than the ball as it needs to: beyond the
        // right edge when the ball is in the left margin.
        mirror = (width + 2 * DOT - x) / Math.max(20, width / 2 - line - marginOf(smallOf()));
      }
      if (lastText && download && downloadPin) {
        // From the last text's having gone up clear of Get Range, which
        // stands in the middle of the window.
        const centred = middle(lastText) - height / 2;
        closing.from = centred + lastText.getBoundingClientRect().height / 2 + download.getBoundingClientRect().height / 2 + 24;
        const pinned = downloadPin.getBoundingClientRect().top + pageScroll.y;
        closing.to = Math.max(closing.from + 1, pinned + OPEN_AFTER * height);
        // On native scroll Get Range is in the middle only once its screen
        // is the window: the hole opens from then, while it is held.
        if (native) {
          closing.from = pinned;
          closing.to = pinned + OPEN_NATIVE * height;
        }
        closing.heard = Math.min(centred, middle(lastCode) - height / 2);
      }
      if (processor) {
        const bounds = processor.getBoundingClientRect();
        strips.font = width < 640 ? 12 : 18;
        strips.horizon = bounds.top + pageScroll.y + (bounds.height / 2.67) * HORIZON_AT;
        strips.at = bounds.top + pageScroll.y + (bounds.height / 2.67) * STRIPS_AT + strips.font * (STRIPS_BELOW - 0.33); // its letters' middle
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
      const small = smallOf();
      const margin = marginOf(small);
      wish.x = width / 2 + side * (width / 2 - margin);
      wish.y = height * (0.5 + 0.17 * Math.sin(turn * 2.3));
      wish.size = mix(Math.log(small), Math.log(DOT), ease(1.5 * height, 0.9 * height, focus) * leaving);
      wish.hold = 0;
      wish.stiffness = STIFFNESS;

      // Settle in the right margin before Color arrives. The fall towards
      // clamp takes over from here, independently of the page's length.
      const right = ease(colorAt - 1.35 * height, colorAt - 0.9 * height, scroll);
      wish.x = mix(wish.x, width - margin, right);

      // Thing, while it is in the middle of the window.
      const off = thing.at - scroll - height / 2;
      const round = ease(0.6 * height, 0.15 * height, off) * ease(-0.6 * height, -0.15 * height, off);
      if (round > 0) {
        wish.x = mix(wish.x, thing.x, round);
        wish.y = mix(wish.y, thing.at - scroll, round);
        wish.size = mix(wish.size, Math.log(thing.radius), round);
        wish.hold = mix(wish.hold, 1, round);
      }

      // The collapse: the first of the three dots. They are a line only as
      // the focal dot is in the middle of the window: coming to it before,
      // leaving it after. There, nothing else moves the ball or changes its size.
      const lined = ease(0.95 * height, 0, focus) * ease(-0.5 * height, 0, focus);
      if (lined > 0) {
        wish.x = mix(wish.x, width / 2 - line, lined);
        wish.y = mix(wish.y, focalAt - scroll, lined);
        wish.size = mix(wish.size, Math.log(DOT), lined);
        wish.hold = mix(wish.hold, 1, lined);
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
        const angle = mix(fall.start, fall.end, Math.max(0, (fallen - FALL_STAYS) / (1 - FALL_STAYS)) ** FALL_PULL);
        const point = armPoint(fall.arm, angle, width, height);
        const swallowed = 1 - ease(0.8, 1, fallen); // the thread itself never gets there
        const grown = ease(holeAt - height * 0.42, statementAt - height * 0.8, scroll);
        const beyond = Math.hypot(width, height + 2 * BLEED) * 0.56; // past the window and what a phone shows beyond it
        // On clamp's middle while it stays, then over to the thread.
        const onThread = ease(FALL_STAYS - 0.12, FALL_STAYS + 0.12, fallen);
        const x = mix(fall.x, width / 2 + point.x * swallowed, onThread);
        const y = mix(mix(fall.at, holeAt + point.y * swallowed, onThread) - scroll, height / 2, grown);
        // Small on clamp's name and down the thread, larger as the hole.
        const thread = mix(fall.size, Math.log(Math.max(20, THREAD_RADIUS * unit)), ease(FALL_STAYS - 0.04, 0.62, fallen));
        const size = mix(mix(thread, Math.log(HOLE_RADIUS * unit), ease(0.74, 0.96, fallen)), Math.log(beyond), grown);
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
    // Away from its place on the line as the ball is from its own, the other way.
    const placeThird = (scroll: number) => {
      const x = ball.x - (width / 2 - line);
      const y = ball.y + scroll - focalAt;
      third.style.translate = `${n(-x * mirror)}px ${n(-y)}px`;
    };
    const n = (value: number) => value.toFixed(2);
    // Scripted scrolling carries the outlines with the page. On native scroll
    // keep the filtered surfaces viewport-sized, not as tall as the essay.
    const native = !pageScroll.inView;
    // On a phone in a scroll view they are no taller either: they are moved
    // along with the window, in the step that scrolls the page.
    const windowed = native || window.matchMedia("(pointer: coarse)").matches;
    const windowTall = `calc(100vh + ${2 * BLEED}px)`;
    let pageShift = 0;
    // The bars' colours as last set (see the strips in the markup).
    let topInSpace = false;
    let bottomInSpace = false;
    const tintBars = (top: boolean, bottom: boolean) => {
      for (const [strip, now, was] of [[topTint, top, topInSpace], [bottomTint, bottom, bottomInSpace]] as const) {
        if (!strip || now === was) continue;
        strip.classList.toggle("inSpace", now);
        // Safari keeps the colour it read until the strip's box changes.
        strip.classList.add("readAgain");
        requestAnimationFrame(() => requestAnimationFrame(() => strip.classList.remove("readAgain")));
      }
      topInSpace = top;
      bottomInSpace = bottom;
    };
    let spaceBehind = false;
    // Any change to the root's own style styles the whole page again, in one
    // frame. Only native scrolling shows the root, so only there is it set.
    const colourBehind = (space: boolean) => {
      const colour = space ? SPACE : "";
      document.body.style.background = colour;
      if (native) document.documentElement.style.background = colour;
    };
    const h = (value: number) => n(value + pageShift);
    function place(scroll: number) {
      pageShift = windowed ? BLEED : scroll;
      const along = native ? 0 : scroll - BLEED; // where a window-sized layer is in the page
      const radius = Math.exp(ball.size);
      const horizon = strips.horizon - scroll;
      // The zoom out: from the macro's code in the middle to space closed.
      if (download) song?.setGraphSpace(ease(closing.heard, closing.to, scroll));
      // The ball, down to the horizon.
      const down = horizon - ball.y;
      let outline = "M0 0";
      seen.right = seen.left; // nothing, unless one of these
      let round = false; // a plain circle, all of it
      // Over the whole window and what a phone shows past it: a plain
      // rectangle with room to spare, so no scroll ever shows its edge.
      const reach = Math.hypot(Math.max(ball.x, width - ball.x), Math.max(ball.y + BLEED, Math.min(horizon, height + BLEED) - ball.y));
      // The end: how far the hole in the middle of the window has opened.
      const opened = reduced.matches ? 0 : Math.max(0, Math.min(1, (scroll - closing.from) / (closing.to - closing.from))) || 0;
      const everywhere = opened < 1 && radius >= reach && horizon > -BLEED;
      // While space fills the window, the page behind it is space too: a
      // phone paints its bars, past the window's ends, in the page's colour.
      const fullSky = everywhere && horizon >= (native ? window.innerHeight : height);
      if (fullSky !== spaceBehind) {
        spaceBehind = fullSky;
        colourBehind(spaceBehind);
      }
      // A phone's bars, each by what lies under it: space at the top once
      // it reaches the window's top, at the bottom only once it fills the
      // window. At once, with no fade.
      tintBars(everywhere && horizon > 0, fullSky);
      const hole = opened < 1 ? (Math.hypot(width, height) / 2 + 2) * opened ** OPEN_PULL : 0;
      const reveal = !downloadPin || reduced.matches || opened >= 1 ? "" : `${n(hole)}px`;
      if (reveal !== lastReveal) {
        lastReveal = reveal;
        // What stands in the middle (Get Range) is cut by the same circle.
        // Said on the cut elements alone, which do not pass it on: what
        // inherits it would be styled again at each scroll.
        for (const element of cut) {
          if (reveal) element.style.setProperty("--space-reveal", reveal);
          else element.style.removeProperty("--space-reveal");
        }
        downloadPin?.toggleAttribute("data-revealing", reveal !== "");
      }
      if (opened >= 1) {
        // Opened past the window: nothing of space is left.
      } else if (everywhere) {
        const bottom = Math.min(horizon, 3 * height);
        outline = `M-9 ${h(-2 * height)}H${n(width + 9)}V${h(bottom)}H-9Z`;
        Object.assign(seen, { left: 0, top: -BLEED, right: width, bottom: Math.min(horizon, height + BLEED) });
      } else if (down >= radius) {
        round = true;
        outline = `M${n(ball.x - radius)} ${h(ball.y)}a${n(radius)} ${n(radius)} 0 1 1 ${n(2 * radius)} 0a${n(radius)} ${n(radius)} 0 1 1 ${n(-2 * radius)} 0Z`;
        Object.assign(seen, { left: ball.x - radius - SEEN_ROOM, top: ball.y - radius - SEEN_ROOM, right: ball.x + radius + SEEN_ROOM, bottom: ball.y + radius + SEEN_ROOM });
      } else if (down > -radius && horizon > -BLEED) {
        const half = Math.sqrt(radius * radius - down * down);
        outline = `M${n(ball.x - half)} ${h(horizon)}A${n(radius)} ${n(radius)} 0 ${down > 0 ? 1 : 0} 1 ${n(ball.x + half)} ${h(horizon)}Z`;
        Object.assign(seen, { left: ball.x - radius - SEEN_ROOM, top: ball.y - radius - SEEN_ROOM, right: ball.x + radius + SEEN_ROOM, bottom: horizon });
      }
      // Less the white ball on the processor, which lies in the page: as much
      // of it as has space all round it.
      const level = strips.at - scroll;
      const inside = Math.min(radius - Math.hypot(width / 2 - ball.x, level - ball.y), horizon - level);
      const white = Math.max(0, Math.min(strips.font * STRIPS_BALL, inside)) || 0;
      if (white > 0) {
        outline += `M${n(width / 2 - white)} ${h(level)}a${n(white)} ${n(white)} 0 1 1 ${n(2 * white)} 0a${n(white)} ${n(white)} 0 1 1 ${n(-2 * white)} 0Z`;
      }
      if (hole > 0) {
        outline += `M${n(width / 2 - hole)} ${h(height / 2)}a${n(hole)} ${n(hole)} 0 1 1 ${n(2 * hole)} 0a${n(hole)} ${n(hole)} 0 1 1 ${n(-2 * hole)} 0Z`;
      }
      // A plain circle is cut as a circle: the browser cuts that exactly. A
      // free outline it draws from a picture of it, which came out a pixel
      // or two taller whenever the code under the ball changed colour on the
      // beat: the ball twitched in time while it held Thing or clamp.
      // With nothing of space to show, its two layers are taken out: as tall
      // as the page and filtering what is behind them, they cost the browser
      // at every scroll even when cut down to nothing.
      const nothing = outline === "M0 0";
      if (nothing !== away) {
        away = nothing;
        invert.style.display = sky.style.display = nothing ? "none" : "";
      }
      // On a phone a plain circle is not cut out of window-sized layers
      // but is all there is of them: Safari on a phone filters and blends
      // each layer's whole box at every frame, and cuts a rounded box itself.
      // (Not while it grows past the window: its box would be the larger.)
      const boxed = windowed && round && !white && !hole && 2 * radius <= 1.25 * width;
      if (boxed) {
        const x = n(ball.x - radius);
        const y = n(ball.y - radius);
        const side = `${n(2 * radius)}px`;
        for (const layer of [invert, sky]) {
          if (layer.style.width !== side) layer.style.width = layer.style.height = side;
          layer.style.transform = `translate(${x}px, ${h(ball.y - radius + along)}px)`;
        }
        // The stars stay still in the window.
        if (skyCanvas) skyCanvas.style.transform = `translate(${-Number(x)}px, ${native ? -Number(y) : n(-(ball.y - radius + scroll) - pageScroll.bleed)}px)`;
      } else if (windowed && !native) {
        for (const layer of [invert, sky]) layer.style.transform = `translate(0px, ${n(along)}px)`;
        if (skyCanvas) skyCanvas.style.transform = `translate(0px, ${n(-along - pageScroll.bleed)}px)`;
      }
      if (boxed !== wasBoxed) {
        wasBoxed = boxed;
        for (const layer of [invert, sky]) {
          layer.classList.toggle("boxed", boxed);
          if (boxed) continue;
          layer.style.width = native ? "" : `${width}px`;
          layer.style.height = native ? "" : windowTall;
          if (native) layer.style.transform = "";
        }
        if (!boxed && native && skyCanvas) skyCanvas.style.transform = "";
      }
      const clip = boxed || windowed && everywhere && horizon >= height + BLEED && !white && !hole && opened < 1
        ? "none"
        : round && !white && !hole
          ? `circle(${n(radius)}px at ${n(ball.x)}px ${h(ball.y)}px)`
          : `path(evenodd, "${outline}")`;
      if (clip !== lastClip) {
        lastClip = clip;
        invert.style.clipPath = sky.style.clipPath = clip;
      }
      spaceBall.x = width / 2;
      spaceBall.y = level;
      spaceBall.radius = white;
      spaceCircle.x = ball.x;
      spaceCircle.y = ball.y;
      spaceCircle.radius = round ? radius : 0;
    }

    // Its own clock: it only goes on by what a frame is worth, so after a
    // frame that took long it carries on from where it was, without a lurch.
    let lived = 0;
    let lastClip = "";
    let wasBoxed = false;
    const skyCanvas = sky.querySelector("canvas");
    let lastReveal = "";
    let away = false;
    let last = performance.now();
    let frame = 0;
    const settle = () => {
      lastScroll = pageScroll.y;
      fallen = fallenAt(lastScroll);
      choose(lived, lastScroll);
      Object.assign(ball, { x: wish.x, y: wish.y, size: wish.size, vx: 0, vy: 0, vsize: 0 });
    };
    // Reduced motion: it stays in the opening, part of the page.
    const still = () => {
      choose(0, 0);
      Object.assign(ball, { x: wish.x, y: wish.y - pageScroll.y, size: wish.size, vx: 0, vy: 0, vsize: 0 });
      place(pageScroll.y);
      third.style.translate = "0 0";
    };
    const loop = (now: number) => {
      frame = perfFrame("ball+layer/frame", loop);
      const elapsed = Math.max(0, Math.min(0.1, (now - last) / 1000));
      last = now;
      const scroll = pageScroll.y;
      fallen += (fallenAt(scroll) - fallen) * (1 - Math.exp(-FALL_EASE * elapsed));
      lived += elapsed;
      choose(lived, scroll);
      // Fixed to the whirlpool, it is carried along with the page.
      ball.y -= (scroll - lastScroll) * wish.hold;
      lastScroll = scroll;
      const steps = Math.max(1, Math.ceil(elapsed / 0.008));
      for (let i = 0; i < steps; i += 1) step(elapsed / steps);
      place(scroll);
      setSpacePan((ball.x / width) * 2 - 1);
      placeThird(scroll);
    };
    const start = () => {
      cancelAnimationFrame(frame);
      frame = 0;
      cover();
      measure();
      if (reduced.matches) {
        still();
        setSpacePan(0);
      } else {
        settle();
        place(pageScroll.y);
        placeThird(pageScroll.y);
        last = performance.now();
        frame = perfFrame("ball+layer/frame", loop);
      }
      // Placed, it shows when the page does: while the page waits for its fonts
      // it is hidden with the rest, never alone in an empty window.
      invert.style.visibility = sky.style.visibility = "inherit";
    };
    // The page moved. In a scroll view that can be after this frame's turn of
    // the loop: what is fixed in the window is put back there at once, so it
    // never rides along with the page for a frame.
    const onScroll = () => {
      if (reduced.matches) return still();
      if (!frame) return;
      const scroll = pageScroll.y;
      if (scroll === lastScroll) return;
      ball.y -= (scroll - lastScroll) * wish.hold;
      lastScroll = scroll;
      place(scroll);
      placeThird(scroll);
    };
    // The layers cover the page from its very top, wherever they stand in it.
    const cover = () => {
      if (native) return;
      // Measured where they stand: put back first if they were taken out.
      if (away) {
        away = false;
        invert.style.display = sky.style.display = "";
      }
      const moved = invert.style.transform;
      for (const layer of [invert, sky]) layer.style.transform = "";
      for (const layer of [invert, sky]) layer.style.height = "0"; // they are not part of the page's height
      for (const layer of [invert, sky]) {
        const parent = layer.offsetParent?.getBoundingClientRect();
        layer.style.top = `${n(-((parent?.top ?? 0) + pageScroll.y))}px`;
        layer.style.left = `${n(-((parent?.left ?? 0) + window.scrollX))}px`;
        layer.style.width = `${document.documentElement.clientWidth}px`;
        layer.style.height = windowed ? windowTall : `${pageScroll.height}px`;
      }
      if (!windowed) return;
      // Sized for the window again: the next step puts them round the ball.
      wasBoxed = false;
      lastClip = "";
      for (const layer of [invert, sky]) {
        layer.classList.remove("boxed");
        layer.style.transform = moved;
      }
    };
    const remeasure = () => {
      cover();
      measure();
      if (reduced.matches) still();
    };

    start();
    const observer = new ResizeObserver(remeasure);
    if (page) observer.observe(page);
    // A toolbar resize alone needn't remeasure every glyph and search
    // the spiral. The sheet resizes on rotation and actual layout changes.
    if (native) observer.observe(sheet);
    else window.addEventListener("resize", remeasure);
    const unfollow = pageScroll.subscribe(onScroll);
    reduced.addEventListener("change", start);
    return () => {
      spaceBall.radius = 0;
      spaceCircle.radius = 0;
      song?.setGraphSpace(0);
      for (const element of cut) element.style.removeProperty("--space-reveal");
      downloadPin?.removeAttribute("data-revealing");
      colourBehind(false);
      topTint.remove();
      bottomTint.remove();
      setSpacePan(0);
      cancelAnimationFrame(frame);
      observer.disconnect();
      window.removeEventListener("resize", remeasure);
      unfollow();
      reduced.removeEventListener("change", start);
    };
  });
</script>

<div class="sheet" aria-hidden="true" bind:this={sheet}>
  <span class="third" style:--size={`${2 * DOT}px`} bind:this={third}></span>
</div>
<!-- What Safari on a phone colours its bars by: one strip fixed at each end
     of the window. They paint nothing (a background clipped to text they do
     not have), but the colour they carry is what the bar above or below
     takes. -->
<div class="barTint atTop" aria-hidden="true" bind:this={topTint}></div>
<div class="barTint atBottom" aria-hidden="true" bind:this={bottomTint}></div>
<div class="spaceBall invert" aria-hidden="true" style:--bleed={`${BLEED}px`} bind:this={invert}></div>
<div class="spaceBall sky" aria-hidden="true" data-perf="ball" style:--bleed={`${BLEED}px`} bind:this={sky}>
  <SkyShader viewportLayer seen={() => seen} />
</div>

<style>
  /* The third dot's place in the page, as wide as the window: it goes
     beyond its edges without widening the page. */
  .sheet {
    position: absolute;
    left: 0;
    width: 100%;
    height: var(--intro-height, 100vh);
    overflow: clip;
    pointer-events: none;
  }

  .third {
    position: absolute;
    width: var(--size);
    height: var(--size);
    top: 50%;
    margin: calc(var(--size) / -2);
    border-radius: 50%;
    background: var(--ink);
  }

  .spaceBall {
    position: absolute;
    z-index: 45; /* over the page and its chip, under the local key panel */
    /* In the page, all of it (placed in script): a phone shows the page
       under its bars, and the space is there too. */
    top: 0;
    left: 0;
    width: 100%;
    visibility: hidden; /* until it is placed */
    pointer-events: none;
  }

  :global(.nativeIntro) .spaceBall {
    position: fixed;
    top: calc(-1 * var(--bleed));
    height: calc(100vh + 2 * var(--bleed));
  }

  /* The ball's own box, and no more (a phone, a plain circle). */
  .spaceBall:global(.boxed) {
    border-radius: 50%;
    overflow: hidden;
  }

  .barTint {
    position: fixed;
    right: 0;
    left: 0;
    z-index: 2147483647;
    height: 0;
    border: 0;
    outline: 0;
    pointer-events: none;
    background-color: var(--paper);
    -webkit-background-clip: text;
    background-clip: text;
    box-shadow: none;
    transition: none;
  }

  .barTint.atTop { top: 0; }
  .barTint.atBottom { bottom: 0; }
  .barTint:global(.inSpace) { background-color: #080b16; }

  /* Only where there are such bars: Safari on a touch device. It reads a
     strip taller than 10px; a change of height makes it read again. */
  @supports (-webkit-touch-callout: none) {
    @media (hover: none) and (pointer: coarse) {
      .barTint { height: 11px; }
      .barTint:global(.readAgain) { height: 12px; }
    }
  }

  .invert {
    -webkit-backdrop-filter: invert(1) hue-rotate(180deg) brightness(1.3);
    backdrop-filter: invert(1) hue-rotate(180deg) brightness(1.3);
  }

  .sky {
    mix-blend-mode: screen;
  }

  .sky :global(.skyShader.viewportLayer) {
    top: calc(-1 * var(--bleed));
    bottom: auto;
    height: calc(100vh + 2 * var(--bleed));
  }

  /* The opening is a window of white for it to cross, the title in the middle. */
  :global(range-essay-page:has([data-space-ball]) .articleHeader) {
    min-height: calc(100svh - 118px);
    padding-block: 0 118px;
    align-items: center;
    border-bottom: 0;
  }
</style>
