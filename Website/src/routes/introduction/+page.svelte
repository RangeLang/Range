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
  import { Text, TextBoxGroup } from "sveltely";
  import { MediaQuery } from "svelte/reactivity";
  import BlackHole from "$lib/components/BlackHole.svelte";
  import Processor from "$lib/components/Processor.svelte";
  import TryRange from "$lib/components/TryRange.svelte";
  import { pageScroll } from "$lib/layout/page-scroll";
  import { onMount } from "svelte";
  import { createIntroduction } from "$lib/intro/introduction";
  import type { Snapshot } from "./$types";

  // Where the reader was, kept across a reload and going back: the page is in
  // a scroll view, which the browser does not restore by itself.
  export const snapshot: Snapshot<number> = {
    capture: () => pageScroll.y,
    restore: (top) => pageScroll.scrollTo(top),
  };

  // The statement in the empty space after the whirlpool.
  const UNDERSTAND = "This is how you understand.";
  import LineFigure from "$lib/intro/LineFigure.svelte";
  import TriangleFigure from "$lib/intro/TriangleFigure.svelte";
  import MacroFigure from "$lib/intro/MacroFigure.svelte";
  import ViewGraph from "$lib/intro/ViewGraph.svelte";
  import UniverseGraph from "$lib/intro/UniverseGraph.svelte";
  import SquareFigure from "$lib/intro/SquareFigure.svelte";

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

  // Thing and the text after it share one screen, spread evenly (as they
  // did when the text was inside Thing's point): the page measures the two,
  // and --thing-gap is the space above Thing, between them and below the
  // text. Thing's point keeps the screen, the text's place included.
  let body: HTMLElement;
  onMount(() => {
    const code = places.get("thing");
    const text = places.get("shapes");
    if (!code || !text) return;
    const measure = () => {
      body.style.setProperty("--thing-code", `${code.getBoundingClientRect().height}px`);
      body.style.setProperty("--thing-text", `${text.getBoundingClientRect().height}px`);
    };
    const sizes = new ResizeObserver(measure);
    sizes.observe(code);
    sizes.observe(text);
    measure();
    return () => sizes.disconnect();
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

    <!-- The opening sentence: a paragraph like the rest, set by the same boxing. -->
    <Text {...paragraph} {...places.text("opening")}>Everything is a graph. Code is one look into it.</Text>

    <Text {...paragraph} {...places.text()}>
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

    <HeldPoint
      dot={{ extraAbove: "70vh" }}
      thing={{ extraAbove: "18vh" }}
    />

    <!-- On Thing's screen, below it, in the room it keeps for this text
         (see --thing-gap): drawn up over the list's gap and into that room. -->
    <Text
      {...paragraph}
      {...places.text("shapes")}
      marginTop="calc(-1 * (var(--gap-thing) + var(--thing-text, 0px) + var(--thing-gap)))"
      marginBottom="var(--thing-gap)"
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

    <Text {...paragraph} {...places.text("macros")} zIndex={3}>
      A <span class="accentTerm">macro</span> runs when the compiler reads
      the declaration it’s attached to. Let’s give it a phrase of three notes.
    </Text>

    <Point layer={3} spaceAbove={1}>
      <div class="macroExample" id="notes" {@attach places.at("requirement")}>
        <CodePiece lines={highlightPiece("notes")} label="Inspect a phrase at compile time and give it a note count" />
      </div>
    </Point>

    <Text {...paragraph} {...places.text("requirementText")} zIndex={3}>
      Before the program runs, the compiler prints
      <span class="accentTerm">first</span>, <span class="accentTerm">second</span>
      and <span class="accentTerm">third</span>. When the program runs,
      it can ask the phrase for its noteCount. The answer is 3.
    </Text>

    <Text {...paragraph} {...places.text("graphQuestion")} zIndex={3} marginTop="var(--gap-thing)">
      Here’s a map of Range itself, from its types and macros to the compiler,
      command-line tools and View framework. Each dot is a declaration.
      The upper paths show what it holds. The lower paths show what it uses.
    </Text>

    <Point layer={2}>
      <ViewGraph />
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={3}>
      A graph can take any shape. Imagine a universe with one star,
      a planet and a moon. The planet orbits the star. The star has a
      luminous material that gives it its color and brightness.
    </Text>

    <Point layer={3}>
      <UniverseGraph />
    </Point>

    <Text {...paragraph} {...places.text("graphIntro")} zIndex={3}>
      Imagine closing a song and opening it again tomorrow. We need to
      save each note and remember where it belongs. For our three notes,
      we can keep each pitch beside its name: first, second or third.
    </Text>

    <Text {...paragraph} {...places.text()} zIndex={3}>
      Turning a phrase into those pairs is called encoding. Building
      the phrase again is decoding. Instead of writing both functions
      by hand, we can replace @notes with <span class="accentTerm">@codable</span>.
    </Text>

    <Point layer={3} spaceAbove={1}>
      <div class="macroExample" id="phrase" {@attach places.at("phrase")}>
        <CodePiece lines={highlightPiece("phrase")} label="Apply codable to Phrase" />
      </div>
    </Point>

    <Text {...paragraph} {...places.text()} zIndex={3}>
      How does the macro know what to save? It looks for
      <span class="accentTerm">Let</span> and <span class="accentTerm">State</span>
      members. Each Field pairs a name with a pitch. The proposed
      <span class="accentTerm">#fields.map</span> syntax would let the compiler
      insert one statement or argument for each of those members.
    </Text>

    <Point layer={3} spaceAbove={1}>
      <div class="macroExample" id="codable" {@attach places.at("macroExample")}>
        <CodePiece lines={highlightPiece("codable")} label="Proposed codable macro for encoding and decoding a phrase" />
      </div>
    </Point>

    <Text {...paragraph} {...places.text("macroResult")} zIndex={3}>
      Here <span class="accentTerm">#target.name</span> becomes Phrase.
      The encoder would save first: 62, second: 66 and third: 69.
      The decoder would look up each name to rebuild the phrase.
      Its middle pitch would still be <span class="accentTerm">66</span>.
    </Text>

    <Point layer={3}>
      <div class="macroExample">
        <CodePiece lines={highlightPiece("roundTrip")} label="Encode and decode a phrase" />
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

    <Point spaceBelow={1}>
      <Processor />
    </Point>

    <!-- The page began with code being one look into the graph. It ends
         on the same sentence, now an invitation: a program of their own. -->
    <Text {...statement} {...places.text()} marginTop="20vh">Code is one look into it. Write yours.</Text>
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
    --thing-gap: max(0px, (100vh - var(--thing-code, 0px) - var(--thing-text, 0px)) / 3);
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

  /* Full width like the code figures above; each piece is centred as a
     block, its lines left-aligned inside. */
  /* The whirlpool's arms run on over the page (a fixed layer, z-index 1).
     What they would cross sits above them on a soft, nearly opaque backing
     (the statement after the whirlpool is a backed Text). */
  .macroExample {
    display: grid;
    justify-items: center;
    grid-template-columns: minmax(0, 1fr);
  }

  .macroExample :global(.codeDeclaration) {
    font-size: clamp(12px, min(3.45vw, 3.7svh), 32px);
    line-height: 1.32;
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
