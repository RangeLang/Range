<script lang="ts">
  import { page } from "$app/state";
  import PhraseFigure from "$lib/intro/PhraseFigure.svelte";
  let instrument = $state(false);
  let relation = $state(0);
  import EssayPage from "$lib/components/EssayPage.svelte";
  import CodePiece from "$lib/components/CodePiece.svelte";
  import { highlightPiece } from "$lib/range-highlight";
  import HeldPoint from "$lib/components/HeldPoint.svelte";
  import MacroWordCloud from "$lib/components/MacroWordCloud.svelte";
  import SpaceBall from "$lib/components/SpaceBall.svelte";
  import GraphChip from "$lib/components/GraphChip.svelte";
  import ReadingText from "$lib/components/ReadingText.svelte";
  import SongKeyOverlay from "$lib/components/SongKeyOverlay.svelte";
  import Point from "$lib/components/Point.svelte";
  import { pageScroll, Text, TextBoxGroup } from "sveltely";
  import { MediaQuery } from "svelte/reactivity";
  import BlackHole from "$lib/components/BlackHole.svelte";
  import TryRange from "$lib/components/TryRange.svelte";
  import { createIntroduction } from "$lib/intro/introduction";
  import type { Snapshot } from "./$types";

  // Where the reader was, kept across a reload and going back: the page is in
  // a scroll view, which the browser does not restore by itself.
  export const snapshot: Snapshot<number> = {
    capture: () => pageScroll.y,
    restore: (top) => {
      if (location.hash !== "#download") pageScroll.scrollTo(top);
    },
  };

  // The statement in the empty space after the whirlpool.
  const UNDERSTAND = "This is how you understand.";
  import LineFigure from "$lib/intro/LineFigure.svelte";
  import TriangleFigure from "$lib/intro/TriangleFigure.svelte";
  import MacroFigure from "$lib/intro/MacroFigure.svelte";
  import SquareFigure from "$lib/intro/SquareFigure.svelte";

  // The one macro the page shows, whole, with the enum it is attached to and
  // a loop over what it gives. Its own comments say what it does; the page's
  // texts do not.
  const caseIterable = highlightPiece("caseIterable");

  // The members figure: "pentacle" (a pentagon of five kinds of member,
  // with case) or "square" (the earlier four). One line switches both
  // figure and text.
  const memberShape: "pentacle" | "square" = "square";
  const memberCount = { pentacle: "five", square: "four" }[memberShape as string];

  // The song, its clock and the canvas its paths are drawn on are the
  // page's; each figure joins them, and every part finds the others in the
  // page's places (see $lib/intro).
  const { places, song } = createIntroduction({ members: memberShape });

  // How the page's texts are set, said once and spread on each Text. Every
  // word the page says outside a figure is one Text, one paragraph, and each
  // is also one of its places' texts: <Text {...paragraph} {...places.text()}>.
  //   paragraph  in the page's serif, at its text size and leading
  //              (--text-size, --text-leading), centred and balanced, at its
  //              narrow measure (--text-measure); a full box, all of them to
  //              the width of the TextBoxGroup, chosen from a little more
  //              room (--text-room), and hidden until it is boxed. On a
  //              phone a box leaves a line it did not break itself centred
  //              and balanced.
  //   statement  a line that stands as a figure: it keeps its own size and
  //              width, and one that fits on one line is left as it is
  //   backed     a statement drawn on a soft, nearly opaque white backing,
  //              as wide as its words, over what passes under it (the
  //              whirlpool's arms, layer 1)
  // A text between the figures is drawn in their layer (zIndex 1).
  const phone = new MediaQuery("max-width: 640px");
  const paragraph = $derived({
    as: "p",
    display: "block",
    width: "fill",
    alignSelf: "center",
    maxWidth: "var(--text-measure)",
    boxMaxWidth: "var(--text-room)",
    fontFamily: "var(--font-range-serif)",
    fontSize: "var(--text-size)",
    lineHeight: "var(--text-leading)",
    color: "oklch(0.4 0.004 255)",
    textAlign: "center",
    balance: true,
    box: true,
    boxAlign: phone.current ? "own" : "justify",
    hiddenUntilBoxed: true,
  } as const);
  // Direction is centered in a full screen. Repeat its lower clearance
  // after Color, including when the code changes size on narrow screens.
  let directionBox = $state<DOMRectReadOnly>();
  const statement = $derived({ ...paragraph, maxWidth: "32em", boxMaxWidth: undefined, box: "wrapped" } as const);
  const backing = "rgb(255 255 255 / 0.93)";
  const backed = $derived({
    ...statement,
    width: undefined,
    position: "relative",
    zIndex: 2,
    background: backing,
    borderRadius: 0,
    shadow: `0 0 36px 28px ${backing}`,
  } as const);

  // Preview the disconnected drafts without taking over the reader's scroll.
  const figure = $derived(page.url.hash.slice(1));

  let body: HTMLElement;

  // The scroll view first follows the hash before the essay has its final
  // height. Keep the linked figure in view until the reader takes over.
  $effect(() => {
    const hash = page.url.hash;
    if (hash !== "#download") return;
    const target = body.querySelector(hash);
    if (!target) return;
    let frame: number;
    const sizes = new ResizeObserver(() => {
      cancelAnimationFrame(frame);
      frame = requestAnimationFrame(() => {
        const top = pageScroll.y + target.getBoundingClientRect().top;
        pageScroll.scrollTo(Math.max(0, top - window.innerHeight * 0.15));
      });
    });
    sizes.observe(body);
    const input = new AbortController();
    const stop = () => {
      sizes.disconnect();
      cancelAnimationFrame(frame);
      input.abort();
    };
    for (const type of ["wheel", "pointerdown", "keydown", "touchstart"]) {
      window.addEventListener(type, stop, { passive: true, signal: input.signal });
    }
    return stop;
  });

</script>

<EssayPage
  title="Intro to Range"
  description="From the graph down to one point"
  category="Introduction"
  date="July 30, 2026"
  heroAlignment="center"
>
  <!-- The page is a list of points, each one default gap (--gap-thing)
       below the last: a Text (a paragraph) or a figure. A point's
       parameters, or a Text's margins, add to the gap. -->
  <div class="introBody" bind:this={body}>
    <!-- Every text of the page is boxed to one width. -->
    <TextBoxGroup>
    <Point spaceAbove={2.5}>
      <MacroWordCloud graphOnly />
    </Point>

    <Text {...paragraph} {...places.text("opening")}>
        The world is made of things and the relationships between them. It
        is a vast space, where context keeps shifting, gradually, in the
        understanding of whoever is looking. Every program you have ever
        written was a piece of that space, drawn in a language that kept the
        lines out of sight.
      </Text>

    <!-- One canvas over the figures, drawing the line, the triangle and the
         square on them; the song places it from the first figure to the last.
         The figures and the texts between them lie under it (layer 1). -->
    <canvas
      class="pathRhythmShader"
      aria-hidden="true"
      data-shader="path-rhythm"
      data-perf="figures"
      data-perf-section="figures"
      data-playing={song.playing}
      data-step={song.step}
      data-triangle-beat={song.triangleBeat}
      data-square-beat={song.squareBeat}
      {@attach places.at("paths")}
    ></canvas>

    <Point layer={1}>
      <LineFigure />
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={1}>
        The two ends can be laid out apart, here and there, copied or
        shared. That is where control comes from. But the meaning never
        splits.
      </Text>
    <!-- Hidden for now.
    <Point>
      <blockquote class="identityQuote">
        Without identity there is only
        <span class="accentTerm">value</span> |
        <span class="accentTerm">no value</span> |
        <span class="accentTerm">many values</span><span class="accentTerm">—</span>never
        <em>this</em> value.
      </blockquote>
    </Point>
    -->

    <Text {...paragraph} {...places.text()} zIndex={1}>
        Nodes come in three forms.
        <span class="accentTerm">Construct</span> gathers values,
        <span class="accentTerm">enum</span> chooses between them,
        <span class="accentTerm">function</span> moves between them.
      </Text>

    <Point layer={1}>
      <TriangleFigure />
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={1}>
        Inside a node, every member is one of {memberCount} things.
        <span class="accentTerm">let</span> is fixed.
        <span class="accentTerm">state</span> can change.
        <span class="accentTerm">binding</span> is someone else's.
        <span class="accentTerm">derived</span> is worked out when asked.
        {#if memberShape === "pentacle"}
          <span class="accentTerm">case</span> is one of a choice.
        {/if}
      </Text>

    <Text {...statement} {...places.text()} zIndex={1}>
        Other languages choose once for the whole type. Range lets each
        member choose.
      </Text>

    <Point layer={1}>
      <SquareFigure />
    </Point>

    <HeldPoint />

    <!-- On Thing's screen: drawn up over the list's gap to below the ball of
         space round the name (which is in the middle of that screen), and
         boxed to the page's one width like every other text. -->
    <Text
      {...paragraph}
      {...places.text("shapes")}
      marginTop="calc(-1 * (var(--gap-thing) + 50vh - var(--thing-text-below)))"
      marginBottom="max(0px, 50vh - var(--thing-text-below) - 3 * var(--text-leading))"
    >
      Everything begins with a name. Braces declare. Angle brackets specialize. Parentheses apply.
    </Text>

    <section class="nowShapes" aria-label="Three forms of declaration"
      style:--direction-height={`${directionBox?.height ?? 0}px`}>
      <Point>
        <div class="nowPiece spread" data-now="enum" {@attach places.at("enumToday")}>
          <div bind:contentRect={directionBox}>
            <CodePiece lines={song.enumCodeLines} label="enum Direction" />
          </div>
        </div>
      </Point>
      <Point>
        <div class="nowPiece" data-now="construct" {@attach places.at("constructToday")}>
          <CodePiece lines={song.constructCodeLines} label="construct Color" />
        </div>
      </Point>
      <Point extraAbove="max(0px, (100vh - var(--direction-height)) / 2)">
        <div class="nowPiece" data-now="function" {@attach places.at("functionToday")}>
          <CodePiece lines={song.functionCodeLines} eyebrow={song.functionCallTokens} label="Generic clamp specialized for Int" />
        </div>
      </Point>
    </section>

    <Point extraAbove="12vh">
      <div data-space-ball="hole" {@attach places.at("hole")}><BlackHole /></div>
    </Point>

    <!-- After the whirlpool, emptiness, and one statement in the middle of it. -->
    <Text {...backed} {...places.text("understand")} data-space-ball="statement" marginTop="45vh" marginBottom="45vh">{UNDERSTAND}</Text>

    <Point layer={2}>
      <MacroFigure />
    </Point>

    <Text {...paragraph} {...places.text("metaprogramming")} zIndex={3}>
      Code can read other code. It can look inside a declaration, ask
      what it holds and write new declarations of its own. This is
      <span class="accentTerm">metaprogramming</span>.
    </Text>

    <Point layer={3} spaceAbove={1}>
      <div class="macroExample caseIterable" id="caseIterable" {@attach places.at("requirement")} {@attach places.at("macroExample")}>
        <CodePiece lines={caseIterable} label="The caseIterable macro reads an enum's cases and gives it a list of them, and a loop prints each one" />
      </div>
    </Point>

    {#if figure === "named"}
    <Text {...paragraph} {...places.text()} zIndex={3}>
      A track has a name. So does an instrument. How do we write
      one function that reads either name?
    </Text>

    <Point layer={3}>
      <div class="macroExample" id="named">
        <CodePiece lines={highlightPiece("named")} label="A name for both a track and an instrument" />
      </div>
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={3}>
      The first <span class="accentTerm">@named</span> gives Track a name.
      The second gives Instrument a name. In label, the same word tells us
      which values the function takes.
    </Text>

    <Point layer={3}>
      <div class="call">
        <button onclick={() => instrument = !instrument} aria-label="Change the argument to label">
          label(item: <span class="accentTerm">{instrument ? "Instrument" : "Track"}</span>(name: "{instrument ? "Bells" : "Orbit"}"))
        </button>
        <output>{instrument ? "Bells" : "Orbit"}</output>
      </div>
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={3}>
      Change Track to Instrument. The function still reads item.name.
      Many languages call this shared part a <span class="accentTerm">protocol</span>.
      Here the macro supplies the member itself.
    </Text>

    {:else if figure === "runs"}
    <Text {...paragraph} {...places.text()} zIndex={3}>
      Here is the array as JSON. Play it. Change the middle number
      from 66 to 65 and play it again.
    </Text>

    <Point layer={3}>
      <PhraseFigure />
    </Point>

    {:else if figure === "next"}
    <Point layer={3}>
      <div class="macroExample" id="next">
        <CodePiece lines={highlightPiece("nextPitch")} label="Raise a pitch by one semitone" />
      </div>
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={3}>
      Which pitch does the last line mean? We can point to its
      declaration. Which number does it hold? We have to say
      when we looked.
    </Text>

    <Point layer={3}>
      <div class="call">
        <div class="facts">
          {#each ["holds", "means", "after"] as word, i}
            <button aria-pressed={relation === i} onclick={() => relation = i}>{word}</button>
          {/each}
        </div>
        <output>{["next holds pitch and the return line.", "The pitch in the sum names the slot above it.", "We add one before we return the result."][relation]}</output>
      </div>
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={3}>
      Suppose pitch is 65. In an ARM64 register called X0, adding
      one can take a single instruction.
    </Text>
    <Point layer={3}>
      <div class="call"><code>ADD X0, X0, #1</code><output>65 → 66</output></div>
    </Point>

    {/if}

    <!-- Get Range is held in the middle of the window, and space opens
         from there like a mask (SpaceBall.svelte, TryRange.svelte). -->
    <Point>
      <TryRange />
    </Point>
    </TextBoxGroup>
  </div>
</EssayPage>

<GraphChip />
<SpaceBall />
<ReadingText />
<SongKeyOverlay />

<style>
  .call {
    text-align:center;
    color:oklch(0.4 0.004 255);
    font:var(--text-size)/var(--text-leading) var(--font-range-serif);
  }
  .call button,.call code {color:var(--ink); font:clamp(12px,3vw,22px)/1.55 var(--font-geist-mono)}
  .call button {border:0; background:none; padding:0; cursor:pointer}
  .call button:hover, .call button[aria-pressed="true"] {color:var(--range); cursor:pointer}
  .call output {display:block; margin-top:20px}
  .facts {display:flex; gap:24px; justify-content:center}

  .accentTerm {
    color: var(--range);
  }

  /* One default gap between any two points, and the texts' measure, room,
     size and leading (read by the page's Texts). */
  .introBody {
    position: relative;
    display: flex;
    flex-direction: column;
    gap: var(--gap-thing);
    --gap-thing: clamp(40px, 6vw, 64px);
    --text-measure: 32em;
    --text-room: 37em;
    --text-size: 17px;
    --text-leading: 28px; /* whole pixels: the drawn text lands exactly on the real one */
    --thing-text-below: max(195px, 25vh); /* from Thing's middle down to its text, clear of the ball round it */
  }

  /* Over the figures, under nothing that they hold (they sit at 1). */
  .pathRhythmShader {
    position: absolute;
    z-index: 2;
    display: block;
    pointer-events: none;
  }

  .identityQuote {
    font-family: var(--font-range-serif);
  }

  /* Phones: the page's own 14px edge plus 2px makes a 16px gutter for text. */
  @media (max-width: 520px) {
    .introBody {
      --text-measure: calc(min(100%, 32em) - 4px);
      --text-room: calc(min(100%, 37em) - 4px);
    }
  }

  .macroExample {
    display: grid;
    justify-items: center;
    grid-template-columns: minmax(0, 1fr);
  }

  .macroExample :global(.codeDeclaration) {
    font-size: clamp(12px, min(3.45vw, 3.7svh), 32px);
    line-height: 1.32;
  }

  /* Twenty-one lines: all of it fits one window. The longest is 29.1em wide,
     and at this size it stays one line on a phone too. */
  .macroExample.caseIterable :global(.codeDeclaration) {
    font-size: clamp(10px, min(3.1vw, 2.7svh), 26px);
  }

  .macroExample :global(.codeLine:empty) {
    height: 0.8em;
  }

  .nowPiece {
    position: relative;
    z-index: 2;
    --backing: rgb(255 255 255 / 0.93);
    background: var(--backing);
    box-shadow: 0 0 36px 28px var(--backing);
  }

  .nowPiece {
    display: grid;
    justify-items: center;
    gap: 22px;
  }

  /* One screen, the piece in the middle of it. */
  .nowPiece.spread {
    align-content: space-evenly;
    gap: 0;
    min-height: 100vh;
  }

  .nowShapes {
    display: flex;
    flex-direction: column;
    gap: calc(var(--gap-thing) + 10vh);
    align-items: center;
    box-sizing: border-box;
    width: 100vw;
    margin-left: calc(50% - 50vw);
    padding: 0 clamp(28px, 10vw, 176px);
  }

  .identityQuote .accentTerm {
    white-space: nowrap;
  }

  .identityQuote {
    margin: 0;
    padding-left: 18px;
    border-left: 2px solid var(--range);
    color: color-mix(in oklch, var(--ink), transparent 14%);
  }

  /* Phones: everything that is read is smaller and centred, like the hero's
     all-caps eyebrow (the texts read the size and leading). Code keeps its
     left edge (its indentation means something); its block is centred. */
  @media (max-width: 640px) {
    .introBody {
      --text-size: 15px;
      --text-leading: 24px;
      text-align: center;
    }

    .introBody.introBody .identityQuote {
      padding: 0;
      border: 0;
      font-size: 18px;
      text-align: center;
      text-wrap: balance;
    }
  }
</style>
