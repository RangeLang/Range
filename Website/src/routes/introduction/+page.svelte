<script lang="ts">
  import EssayPage from "$lib/components/EssayPage.svelte";
  import CodePiece, { codeLines, type CodeLine, type CodeToken } from "$lib/components/CodePiece.svelte";
  import { codeRhythm } from "$lib/audio/code-rhythm.svelte";
  import { clampLineParts, highlightPiece, steppedLine, tagParts } from "$lib/range-highlight";
  import HeldPoint from "$lib/components/HeldPoint.svelte";
  import MacroWordCloud from "$lib/components/MacroWordCloud.svelte";
  import SpaceBall from "$lib/components/SpaceBall.svelte";
  import GraphChip from "$lib/components/GraphChip.svelte";
  import ReadingText from "$lib/components/ReadingText.svelte";
  import SongKeyOverlay from "$lib/components/SongKeyOverlay.svelte";
  import Point from "$lib/components/Point.svelte";
  import Text from "$lib/components/Text.svelte";
  import { TextBoxGroup } from "sveltely";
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
  import SquareFigure from "$lib/intro/SquareFigure.svelte";
  import EnumFigure from "$lib/intro/EnumFigure.svelte";
  import ConstructFigure from "$lib/intro/ConstructFigure.svelte";
  import FunctionFigure from "$lib/intro/FunctionFigure.svelte";

  // The members figure: "pentacle" (a pentagon of five kinds of member,
  // with case) or "square" (the earlier four). One line switches both
  // figure and text.
  const memberShape: "pentacle" | "square" = "square";
  const memberCount = { pentacle: "five", square: "four" }[memberShape as string];

  // The song, its clock and the canvas its paths are drawn on are the
  // page's; each figure joins them, and every part finds the others in the
  // page's places (see $lib/intro).
  const { places, song } = createIntroduction({ members: memberShape });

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

  // After the collapse: the same things as Range writes them today, each
  // animated and sounding on the page rhythm (see code-rhythm.svelte.ts).
  // Color and clamp are from Language/Core/Color.range (ui-framework) and
  // Language/Functions/Math.range; the enum is the bare-name shape George
  // intends for it (not something the compiler accepts yet).

  // The sources live in src/lib/code-pieces.ts (edit them there); their
  // highlighting comes from the compiler's roles or the hand-marked ones.
  const enumTodayLines = highlightPiece("directionToday");
  const colorTodayLines = highlightPiece("colorToday");
  const clampTodayLines = highlightPiece("clampToday");

  // The enum lights its cases in turn on the rhythm's off-beats.
  // Each lights on its turn, then fades to grey until its next turn.
  const enumNow = $derived(
    enumTodayLines.map((line, index) =>
      index > 0 && index < enumTodayLines.length - 1
        ? steppedLine(line, codeRhythm.enumFades[index - 1] ?? 0)
        : line),
  );

  // The construct strums: its members flash in turn, then glow and fade.
  const colorNow = $derived(
    colorTodayLines.map((line, index) =>
      index > 0 && index < colorTodayLines.length - 1
        ? steppedLine(line, codeRhythm.constructGlow[index - 1] ?? 0)
        : line),
  );

  // Today's clamp runs the same call as the one above, half a call later:
  // condition first, then the outcome if it holds; numbers roll.
  // Today's clamp steps on the highlighted source: each body line is split
  // into its condition and outcome parts; a part is lit while it runs, half
  // lit once run this call, grey otherwise (flushed each call).
  const clampBodyLines = [4, 5, 6, 7];
  function clampNow(): CodeLine[] {
    const call = codeRhythm.call;
    const step = call && call.activeStep >= 0 ? call.steps[call.activeStep] : undefined;
    return clampTodayLines.map((line, index) => {
      const bodyLine = clampBodyLines.indexOf(index);
      if (bodyLine < 0) return line;
      const here = step?.line === bodyLine ? step.part : undefined;
      const ran = (call?.steps ?? [])
        .slice(0, call && call.activeStep >= 0 ? call.activeStep + 1 : call?.doneSteps ?? 0)
        .filter((done) => done.line === bodyLine)
        .map((done) => done.part);
      const fade = call && call.activeStep >= 0 ? 1 : call?.pathFade ?? 1;
      const text = line.tokens.map((token) => token.text).join("");
      return {
        indent: line.indent,
        tokens: tagParts(line.tokens, clampLineParts(text)).map((token) => ({
          ...token,
          lit: token.part !== undefined && ran.includes(token.part),
          fade: token.part !== undefined && ran.includes(token.part) ? fade : undefined,
        })),
        active: here !== undefined,
        partial: true,
        dim: true,
      };
    });
  }
  type CodeStepPart = "condition" | "outcome" | "whole";
  const functionNow = $derived(clampNow());
  // The call, its numbers rolling together, and the result rolling in.
  const callNow = $derived<CodeToken[]>([
    { text: "Math.clamp(value: ", kind: "plain" },
    { text: "", kind: "number", value: codeRhythm.call?.example.value ?? 12 },
    { text: ", low: ", kind: "plain" },
    { text: "", kind: "number", value: codeRhythm.call?.example.low ?? 0 },
    { text: ", high: ", kind: "plain" },
    { text: "", kind: "number", value: codeRhythm.call?.example.high ?? 10 },
    { text: ")", kind: "plain" },
    { text: "", kind: "number", value: codeRhythm.shownResult, accent: true },
  ]);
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
       parameters modify the default. -->
  <div class="introBody" bind:this={body}>
    <!-- Every text of the page is boxed to one width. -->
    <TextBoxGroup>
    <Point spaceAbove={2.5}>
      <MacroWordCloud graphOnly />
    </Point>

    <!-- The opening sentence: a paragraph like the rest, set by the same boxing. -->
    <Text name="opening">Everything is a graph. Code is one look into it.</Text>

    <Text>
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

    <Text layer={1}>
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

    <Text layer={1}>
        Nodes come in three forms.
        <span class="accentTerm">Construct</span> gathers values,
        <span class="accentTerm">enum</span> chooses between them,
        <span class="accentTerm">function</span> moves between them.
      </Text>

    <Point layer={1}>
      <TriangleFigure />
    </Point>

    <Text layer={1}>
        Inside a node, every member is one of {memberCount} things.
        <span class="accentTerm">let</span> is fixed.
        <span class="accentTerm">state</span> can change.
        <span class="accentTerm">binding</span> is someone else's.
        <span class="accentTerm">derived</span> is worked out when asked.
        {#if memberShape === "pentacle"}
          <span class="accentTerm">case</span> is one of a choice.
        {/if}
      </Text>

    <Text statement layer={1}>
        Other languages choose once for the whole type. Range lets each
        member choose.
      </Text>

    <Point layer={1}>
      <SquareFigure />
    </Point>

    <Point layer={1}>
      <EnumFigure />
    </Point>

    <Point layer={1}>
      <ConstructFigure />
    </Point>

    <Point layer={1}>
      <FunctionFigure />
    </Point>

    <HeldPoint
      dot={{ extraAbove: "70vh" }}
      thing={{ extraAbove: "18vh" }}
    />

    <!-- On Thing's screen, below it, in the room it keeps for this text
         (see --thing-gap). -->
    <Text
      name="shapes"
      spaceAbove={0}
      extraAbove="calc(-1 * (var(--thing-text, 0px) + var(--thing-gap)))"
      extraBelow="var(--thing-gap)"
    >
        A shape is only a name. Construct, enum, switch, all of them names for
        what we need to do. Under the names, one structure, hollow the way bone
        is hollow. Nothing fills it, and it holds.
      </Text>

    <section class="nowShapes" aria-label="The same shapes, written as Range writes them now">
      <Point>
        <div class="nowPiece spread" data-now="enum" {@attach places.at("enumToday")}>
          <CodePiece lines={enumNow} label="An enum, as Range means to write it" />
        </div>
      </Point>
      <Point extraAbove="10vh">
        <div class="nowPiece" data-now="construct" {@attach places.at("constructToday")}>
          <CodePiece lines={colorNow} label="A construct today: Color" />
        </div>
      </Point>
      <Point extraAbove="30vh">
        <div class="nowPiece" data-now="function" {@attach places.at("functionToday")}>
          <CodePiece lines={functionNow} eyebrow={callNow} label="A function today: Math.clamp" />
        </div>
      </Point>
    </section>

    <Point>
      <div data-space-ball="hole" {@attach places.at("hole")}><BlackHole /></div>
    </Point>

    <!-- After the whirlpool, emptiness, and one statement in the middle of it. -->
    <Text statement name="understand" data-space-ball="statement" extraAbove="45vh" extraBelow="45vh">{UNDERSTAND}</Text>

    <Point spaceBelow={1}>
      <Processor />
    </Point>

    <!-- The page began with code being one look into the graph. It ends
         on the same sentence, now an invitation: a program of their own. -->
    <Text statement extraAbove="20vh">Code is one look into it. Write yours.</Text>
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
  .accentTerm {
    color: var(--range);
  }

  /* One default gap between any two points, and the paragraphs' measure,
     size and leading (read by Point.svelte). */
  .introBody {
    position: relative;
    display: flex;
    flex-direction: column;
    --gap-thing: clamp(40px, 6vw, 64px);
    --text-measure: 32em;
    --text-size: 17px;
    --text-leading: 28px; /* whole pixels: the drawn text lands exactly on the real one */
    --text-paragraph-gap: 14px;
    --thing-gap: max(0px, (100vh - var(--thing-code, 0px) - var(--thing-text, 0px)) / 3);
  }

  /* Over the figures, under nothing that they hold (they sit at 1). */
  .pathRhythmShader {
    position: absolute;
    z-index: 2;
    display: block;
    pointer-events: none;
  }

  .introBody :global(p) {
    color: oklch(0.4 0.004 255);
    text-align: center;
    text-wrap: balance;
  }

  .introBody :global(p[data-statement]),
  .identityQuote {
    font-family: var(--font-range-serif);
  }

  /* Statements are figures: they keep the size they had. */
  .introBody :global(p[data-statement]) {
    margin: 0;
    font-size: var(--text-size);
    line-height: var(--text-leading);
    max-width: 32em;
    margin-inline: auto;
  }

  /* Phones: the page's own 14px edge plus 2px makes a 16px gutter for text. */
  @media (max-width: 520px) {
    .introBody :global(.textPoint) {
      padding-inline: 2px;
    }
  }

  /* Full width like the code figures above; each piece is centred as a
     block, its lines left-aligned inside. */
  /* The whirlpool's arms run on over the page (a fixed layer, z-index 1).
     What they would cross sits above them on a soft, nearly opaque backing. */
  .nowPiece,
  .introBody :global([data-text="understand"]) {
    position: relative;
    z-index: 2;
    --backing: rgb(255 255 255 / 0.93);
    background: var(--backing);
    box-shadow: 0 0 36px 28px var(--backing);
  }

  .introBody :global([data-text="understand"]) {
    width: fit-content;
    margin-inline: auto !important;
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
     all-caps eyebrow. Code keeps its left edge (its indentation means
     something); its block is centred. The doubled class outranks the essay
     page's own paragraph sizes. */
  @media (max-width: 640px) {
    .introBody {
      --text-size: 15px;
      --text-leading: 24px;
      --text-paragraph-gap: 13px;
      text-align: center;
    }

    .introBody.introBody :global(p),
    .introBody.introBody :global(p[data-statement]) {
      font-size: var(--text-size);
      line-height: var(--text-leading);
      text-align: center;
      text-wrap: balance;
    }

    /* A boxed paragraph keeps the phone's alignment and wrapping, which
       outranked the box's own here before it came from Sveltely (inline).
       Each of its lines ends in a break, so text-align-last sets them all. */
    .introBody.introBody :global(p[data-sveltely-box="set"]) {
      text-align: center !important;
      text-wrap: balance !important;
    }

    /* The all-caps lines: the hero eyebrow's size. */
    .introBody.introBody :global(p.description),
    .introBody.introBody :global(.expression) {
      font-size: 10px;
      line-height: 1.6;
      letter-spacing: 0.1em;
      text-align: center;
    }

    .introBody.introBody :global(.figureHeader) {
      justify-content: center;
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
