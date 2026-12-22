<script lang="ts">
  import CodePiece from "$lib/components/CodePiece.svelte";
  import DownloadRangeApp from "$lib/components/DownloadRangeApp.svelte";
  import { highlightPiece } from "$lib/range-highlight";
  import { getContext, onMount } from "svelte";
  import { RANGE_SOUND_MANAGER_CONTEXT, type RangeSoundManager } from "$lib/audio/sound-manager";
  import { pageScroll } from "sveltely";
  import { getIntroduction } from "$lib/intro/introduction";
  import { createMandelbrotGlide } from "$lib/audio/mandelbrot";
  import { advanceHue, hueMix } from "$lib/try/mandelbrot";
  import printed from "$lib/try/Mandelbrot.txt?raw";
  import MandelbrotWorker from "$lib/try/mandelbrot.worker?worker";

  const sound = getContext<RangeSoundManager | undefined>(RANGE_SOUND_MANAGER_CONTEXT);
  const introduction = getIntroduction();
  const song = introduction?.song;
  const places = introduction?.places;
  // Get Range stands in the middle of the window from the last text's being
  // there until space has gone from round it (SpaceBall.svelte), then goes
  // on with the page.
  const HOLD = 0.6; // window heights it stays after its own screen is the window
  let pin: HTMLElement;
  let stage: HTMLElement;
  // Its icon, not its whole block, is what stands in the exact middle: the
  // hole in space opens round that point.
  let block: HTMLElement;
  let lift = 0;
  let source: HTMLElement;
  let picture: HTMLElement;
  let shownPicture = $state(printed.trimEnd());
  let reduced = $state(false);
  let visible = $state(false);
  let solver: Worker | undefined;
  let pending = false;

  const glide = createMandelbrotGlide();
  let pitch = 0;
  let pictureVisible = false;
  let progress = 0;
  const nearby = new Set<HTMLElement>();
  // While the page is moving, the colours stand still: each of their changes
  // restyles every token in view, and the scroll comes first.
  const SETTLE = 120; // ms after the last scroll
  let scrolledAt = -Infinity;
  let mix = "0";

  // Only animate nearby lines.
  $effect(() => {
    if (reduced || !CSS.supports("color", "oklch(from red l c h)")) return;
    let frame = 0;
    let angle = 0;
    let last = 0;
    const tick = (now: number) => {
      frame = requestAnimationFrame(tick);
      const elapsed = now - last;
      // Twenty times a second: each turn restyles every token in view.
      if (elapsed < 1000 / 20 - 1 || now - scrolledAt < SETTLE) return;
      last = now;
      if (progress <= 0.12 && angle === 0) return;
      angle = advanceHue(angle, Math.min(elapsed, 100) / 1000, progress, pitch);
      for (const line of nearby) line.style.setProperty("--turn", angle.toFixed(2));
    };
    const observer = new IntersectionObserver(entries => {
      for (const { target, isIntersecting } of entries) {
        const element = target as HTMLElement;
        if (isIntersecting) {
          nearby.add(element);
          element.style.setProperty("--hue-mix", mix);
          element.style.setProperty("--turn", String(angle));
        } else {
          nearby.delete(element);
          element.style.removeProperty("--hue-mix");
          element.style.removeProperty("--turn");
        }
        element.toggleAttribute("data-drift", isIntersecting);
      }
      if (nearby.size && !frame) {
        last = performance.now();
        frame = requestAnimationFrame(tick);
      } else if (!nearby.size) {
        cancelAnimationFrame(frame);
        frame = 0;
      }
    }, { rootMargin: "80px 0px" });
    source.querySelectorAll(".codeLine").forEach(line => observer.observe(line));
    return () => {
      observer.disconnect();
      nearby.clear();
      cancelAnimationFrame(frame);
    };
  });

  onMount(() => {
    const motion = matchMedia("(prefers-reduced-motion: reduce)");
    const syncMotion = () => { reduced = motion.matches; };
    syncMotion();
    motion.addEventListener("change", syncMotion);
    let held = "";
    const update = () => {
      // Read every place first, then write: a read after a write makes the
      // browser lay the page out again in the middle of a scroll.
      const text = places?.get("macroExample")?.getBoundingClientRect();
      const pinTop = pin.getBoundingClientRect().top;
      const moved = parseFloat(source.style.translate.split(" ")[1] ?? "0") || 0;
      const sourceRect = source.getBoundingClientRect();
      // Where the program lies in the page, not where it is held.
      const start = sourceRect.top - moved;
      const sourceEnd = sourceRect.bottom - moved;
      const { top, bottom, height } = picture.getBoundingClientRect();
      let hold = "";
      let under = "";
      if (pageScroll.inView && !motion.matches) {
        // Held in the window before its own place comes up, and after.
        const early = text ? Math.min(0, text.top + text.height / 2 - window.innerHeight / 2 - pinTop) : 0;
        const by = Math.max(early, Math.min(HOLD * window.innerHeight, -pinTop));
        hold = `0 ${by.toFixed(2)}px`;
        // The program's first lines are held with it, under it, until then.
        under = `0 ${(by - HOLD * window.innerHeight).toFixed(2)}px`;
      }
      if (hold !== held) {
        held = hold;
        stage.style.translate = hold;
        source.style.translate = under;
      }
      // Crossfade over the whole program, reaching full level at the centred image.
      const span = top - start + (window.innerHeight + height) / 2;
      const enter = (window.innerHeight - start) / Math.max(1, span);
      song?.setGraphRelease(enter);
      const presence = Math.max(0, Math.min(1, enter, bottom / Math.max(1, height)));
      sound?.setLayerPresence("mandelbrot", presence);
      progress = presence;
      // In fiftieths: every change restyles each token of the lines in view.
      const nextMix = (Math.round(hueMix(progress) * 50) / 50).toFixed(2);
      if (nextMix !== mix) {
        mix = nextMix;
        for (const line of nearby) line.style.setProperty("--hue-mix", mix);
      }
      pictureVisible = top < window.innerHeight && bottom > 0;
      visible = pictureVisible || (presence > 0.12 && sourceEnd > 0);
    };
    const centre = () => {
      const icon = block.querySelector("img")?.getBoundingClientRect();
      const room = stage.getBoundingClientRect();
      if (!icon || !icon.height) return;
      lift += room.top + room.height / 2 - (icon.top + icon.height / 2);
      block.style.translate = `0 ${lift.toFixed(2)}px`;
    };
    const centring = new ResizeObserver(centre);
    centring.observe(stage);
    centring.observe(block);
    const unsubscribe = pageScroll.subscribe(() => {
      scrolledAt = performance.now();
      update();
    });
    const resize = new ResizeObserver(update);
    resize.observe(source);
    resize.observe(picture);
    window.addEventListener("resize", update);
    update();
    return () => {
      unsubscribe();
      motion.removeEventListener("change", syncMotion);
      solver?.terminate();
      resize.disconnect();
      centring.disconnect();
      window.removeEventListener("resize", update);
      song?.setGraphRelease(0);
      sound?.setLayerPresence("mandelbrot", 0);
    };
  });

  $effect(() => {
    if (!visible || reduced) return;
    // Don't queue frames if a deep orbit takes longer than one frame.
    solver ??= new MandelbrotWorker();
    const worker = solver;
    worker.onmessage = ({ data }) => {
      pending = false;
      if (!visible || reduced || document.hidden) return;
      if (pictureVisible && data.shown) shownPicture = data.text;
      const next = glide(data.saliency, data.seconds);
      pitch = next.pitch;
      song?.followMandelbrot(next.target);
    };
    let raf = 0;
    let last = performance.now();
    let sinceFrame = 0;

    const tick = (now: number) => {
      const dt = Math.min(0.1, (now - last) / 1000);
      last = now;
      if (document.visibilityState === "visible") {
        sinceFrame += dt * 1000;
        // The slow pitch envelope needs fewer samples than the terminal image.
        if (!pending && sinceFrame >= 1000 / (pictureVisible ? 30 : 12)) {
          pending = true;
          worker.postMessage({ seconds: Math.min(0.1, sinceFrame / 1000), shown: pictureVisible });
          sinceFrame = 0;
        }
      }
      raf = requestAnimationFrame(tick);
    };
    raf = requestAnimationFrame(tick);
    return () => cancelAnimationFrame(raf);
  });
</script>

<div class="revealed" style:--hold={HOLD} {@attach places?.at("downloadPin")}>
  <div class="pin" bind:this={pin}>
    <div class="stage" data-space-cut bind:this={stage}>
      <div bind:this={block}>
        <DownloadRangeApp />
      </div>
    </div>
  </div>
  <div class="under">
    <div id="mandelbrot-source" data-space-cut bind:this={source}>
      <CodePiece lines={highlightPiece("mandelbrot")} label="Terminal Mandelbrot in Range" />
    </div>
  </div>
</div>

<div class="pictureStage">
  <pre id="mandelbrot" bind:this={picture} aria-label="Mandelbrot set in the terminal"><code>{shownPicture}</code></pre>
</div>

<style>
  /* One screen, Get Range in the middle of it, kept in the window a while.
     Until space has gone it is seen only through the hole that opens there
     (--space-reveal, SpaceBall's: unset when there is no space left). */
  /* The pin ends short of its held screen, so the program below is already
     in the window's last tenth while Get Range stands in the middle (less
     the program's own margin above, #mandelbrot-source's). The program is
     held there with it and seen through the same hole. */
  .revealed {
    --peek: 10vh;
  }

  .pin {
    height: calc((1 + var(--hold)) * var(--intro-height, 100dvh) - var(--peek) - clamp(72px, 14svh, 160px));
  }

  /* Its empty lower part lies over the program's first lines: let them through. */
  .stage {
    pointer-events: none;
  }

  .stage > div {
    pointer-events: auto;
  }

  .stage {
    display: grid;
    place-items: center;
    height: var(--intro-height, 100dvh);
  }

  /* Not inherited: set on the two cut elements (data-space-cut) at each
     scroll, it must not restyle the program's thousands of tokens. */
  @property --space-reveal {
    syntax: "<length>";
    inherits: false;
    initial-value: 0px;
  }

  /* Cut only while the hole is opening (data-revealing, SpaceBall's): a cut
     left on would end the program a few screens down. */
  .revealed:global([data-revealing]) .stage {
    clip-path: circle(var(--space-reveal) at 50% 50%);
  }

  /* The hole's middle is the window's, which is this far above the program's top. */
  .revealed:global([data-revealing]) #mandelbrot-source {
    clip-path: circle(var(--space-reveal) at 50% calc(var(--peek) - var(--intro-height, 100dvh) / 2));
  }

  :global(.nativeIntro) .stage {
    position: sticky;
    top: 0;
  }

  /* On native scroll both are held by sticking, for the same length: the
     program's box is pulled up under Get Range's screen and is longer than
     the program by the hold. */
  @media (prefers-reduced-motion: no-preference) {
    :global(.nativeIntro) .pin {
      height: calc((1 + var(--hold)) * var(--intro-height, 100dvh));
    }

    :global(.nativeIntro) .under {
      margin-top: calc(-1 * (var(--hold) * var(--intro-height, 100dvh) + var(--peek)));
    }

    :global(.nativeIntro) .under::after {
      content: "";
      display: block;
      height: calc(var(--hold) * var(--intro-height, 100dvh));
    }

    :global(.nativeIntro) #mandelbrot-source {
      position: sticky;
      top: calc(var(--intro-height, 100dvh) - var(--peek));
      margin-top: 0;
    }
  }

  @media (prefers-reduced-motion: reduce) {
    .pin { height: auto; }
    .stage { height: auto; }
    .revealed:global([data-revealing]) .stage,
    .revealed:global([data-revealing]) #mandelbrot-source { clip-path: none; }
  }

  #mandelbrot-source {
    display: grid;
    grid-template-columns: minmax(0, 1fr);
    justify-items: center;
    margin-block: clamp(72px, 14svh, 160px);
  }

  #mandelbrot-source :global(.codeDeclaration) {
    font-size: clamp(12px, 3.4vw, 16px);
    line-height: 1.32;
  }

  @media (prefers-reduced-motion: no-preference) {
    #mandelbrot-source :global([data-drift] .roleToken) {
      /* Rotate the palette as one. Muted roles stop at 0.06 chroma;
         even the quietest declaration starts at 0.08. */
      color: oklch(from var(--token-color) l
        calc(c + var(--hue-mix) * clamp(0, (c - 0.07) * 2, 0.035))
        calc(h + var(--turn) * clamp(0, (c - 0.07) * 100, 1)));
    }
  }

  .pictureStage {
    display: grid;
    grid-template-columns: minmax(0, 1fr);
    place-items: center;
    min-height: var(--intro-height, 100svh);
    padding-block: 26px;
  }

  #mandelbrot {
    width: fit-content;
    max-width: 100%;
    margin: 0;
    padding: 6px 8px;
    border: 1px solid var(--line);
    border-radius: 4px;
    background: none;
    font: min(13px, calc((100vw - 80px) / 44)) / 1.25 var(--font-geist-mono), monospace;
    letter-spacing: 0;
    text-align: left;
    white-space: pre;
  }

  #mandelbrot code {
    display: block;
    font: inherit;
  }
</style>
