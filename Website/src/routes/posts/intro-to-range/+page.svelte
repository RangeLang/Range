<script lang="ts">
  import EssayPage from "$lib/components/EssayPage.svelte";
  import CodePiece, { codeLines, type CodeLine, type CodeToken } from "$lib/components/CodePiece.svelte";
  import { codeRhythm } from "$lib/audio/code-rhythm.svelte";
  import { clampLineParts, highlightPiece, steppedLine, tagParts } from "$lib/range-highlight";
  import HeldPoint from "$lib/components/HeldPoint.svelte";
  import MacroWordCloud from "$lib/components/MacroWordCloud.svelte";
  import SkyShader from "$lib/components/SkyShader.svelte";
  import GraphChip from "$lib/components/GraphChip.svelte";
  import ReadingText from "$lib/components/ReadingText.svelte";
  import SongKeyOverlay from "$lib/components/SongKeyOverlay.svelte";
  import Point from "$lib/components/Point.svelte";
  import BlackHole from "$lib/components/BlackHole.svelte";
  import Processor from "$lib/components/Processor.svelte";

  // The statement in the empty space after the whirlpool.
  const UNDERSTAND = "This is how you understand.";
  import ThreeFourRhythm from "$lib/components/ThreeFourRhythm.svelte";

  // The members figure: "pentacle" (a pentagon of five kinds of member,
  // with case) or "square" (the earlier four). One line switches both
  // figure and text.
  const memberShape: "pentacle" | "square" = "square";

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

{#snippet heroShader()}
  <SkyShader />
{/snippet}

<EssayPage
  title="Intro to Range"
  description="From the graph down to one point"
  category="Introduction"
  date="July 30, 2026"
  {heroShader}
  heroShaderOpacity={1}
  heroShaderFade={false}
  heroAlignment="center"
  heroTone="inverse"
  heroVariant="saturated-p3"
>
  <!-- The page is a list of points, each one default gap (--gap-thing)
       below the last. kind="text" marks real paragraphs; everything else is
       a figure. A point's parameters modify the default. -->
  <div class="introBody">
    <Point spaceAbove={2.5}>
      <MacroWordCloud graphOnly />
    </Point>

    <Point kind="text">
      <p>
        The world is made of things and the relationships between them. It
        is a vast space, where context keeps shifting, gradually, in the
        understanding of whoever is looking. Every program you have ever
        written was a piece of that space, drawn in a language that kept the
        lines out of sight.
      </p>
      <p>
        Range draws the lines. Every declaration is the same kind of node, a
        name and what lives inside it, and the
        <span class="accentTerm">macro</span> written on top says what it is.
        A macro reads the node it sits on and gives back more graph.
      </p>
    </Point>

    <ThreeFourRhythm members={memberShape}>
      {#snippet bindingIntro()}
        <Point kind="text">
          <p>
            Come closer to one node. Inside it, every member says how it holds
            what it holds. Fixed, or free to change. Its own, or seen through
            someone else. Kept, or worked out each time it is asked.
          </p>
        </Point>
      {/snippet}

      {#snippet bindingDetail()}
        <Point>
          <p class="statement">
            {#if memberShape === "pentacle"}
              Five points: <span class="accentTerm">let</span>,
              <span class="accentTerm">state</span>,
              <span class="accentTerm">binding</span>,
              <span class="accentTerm">derived</span>,
              <span class="accentTerm">case</span>.
            {:else}
              Four corners: <span class="accentTerm">let</span>,
              <span class="accentTerm">state</span>,
              <span class="accentTerm">binding</span>,
              <span class="accentTerm">derived</span>.
            {/if}
            Other languages choose
            once for the whole type. Range lets each member choose, so the
            pieces fit together any way they need to.
          </p>
        </Point>
      {/snippet}

      {#snippet functionIntro()}
        <Point kind="text">
          <p>
            Pull back one step. The nodes themselves come in three forms.
            <span class="accentTerm">Construct</span> gathers values together,
            <span class="accentTerm">enum</span> chooses between them, and
            <span class="accentTerm">function</span> is what moves between
            them. Shape, choice, and behavior. Three corners, and nothing else is
            needed.
          </p>
        </Point>
      {/snippet}

      {#snippet identityDetail()}
        <Point kind="text">
          <p>
            The two ends can be laid out apart, here and there, copied or
            shared. That is where control comes from. But the meaning never
            splits.
          </p>
        </Point>
        <Point>
          <blockquote class="identityQuote">
            Without identity there is only
            <span class="accentTerm">value</span> |
            <span class="accentTerm">no value</span> |
            <span class="accentTerm">many values</span><span class="accentTerm">—</span>never
            <em>this</em> value.
          </blockquote>
        </Point>
      {/snippet}
    </ThreeFourRhythm>

    <HeldPoint
      name="the collapse of meaning"
      dot={{ extraAbove: "70vh" }}
      thing={{ extraAbove: "18vh" }}
    >
      <Point kind="text" spaceAbove={0}>
        <p>
          A shape is only a name. Construct, enum, switch, all of them names for
          what we need to do. Under the names, one structure, hollow the way bone
          is hollow. Nothing fills it, and it holds.
        </p>
      </Point>
    </HeldPoint>

    <section class="nowShapes" aria-label="The same shapes, written as Range writes them now">
      <Point>
        <div class="nowPiece spread" data-now="enum">
          <CodePiece lines={enumNow} label="An enum, as Range means to write it" />
          <p class="nowCaption">A name that names groups.</p>
        </div>
      </Point>
      <Point extraAbove="10vh">
        <div class="nowPiece" data-now="construct">
          <CodePiece lines={colorNow} label="A construct today: Color" />
        </div>
      </Point>
      <Point extraAbove="30vh">
        <div class="nowPiece" data-now="function">
          <CodePiece lines={functionNow} eyebrow={callNow} label="A function today: Math.clamp" />
        </div>
      </Point>
    </section>

    <Point>
      <BlackHole />
    </Point>

    <!-- After the whirlpool, emptiness, and one statement in the middle of it. -->
    <Point extraAbove="45vh" extraBelow="45vh">
      <p class="statement understand">{UNDERSTAND}</p>
    </Point>

    <Point spaceBelow={1}>
      <Processor />
    </Point>
  </div>
</EssayPage>

<GraphChip />
<ReadingText />
<SongKeyOverlay />

<style>
  .accentTerm {
    color: var(--range);
  }

  /* One default gap between any two points, and the paragraphs' measure,
     size and leading (read by Point.svelte). */
  .introBody {
    display: flex;
    flex-direction: column;
    --gap-thing: clamp(40px, 6vw, 64px);
    --text-measure: 32em;
    --text-size: 17px; /* full size, while read (ReadingText) */
    --text-leading: 28px; /* whole pixels: the drawn text lands exactly on the real one */
    --text-paragraph-gap: 14px;
  }

  .introBody :global(p) {
    color: oklch(0.4 0.004 255);
    text-align: center;
    text-wrap: balance;
  }

  .introBody :global(p.statement),
  .introBody :global(.macroBridge p),
  .identityQuote {
    font-family: var(--font-range-serif);
  }

  /* Statements are figures: they keep the size they had. */
  .introBody :global(p.statement) {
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
  .understand {
    position: relative;
    z-index: 2;
    --backing: rgb(255 255 255 / 0.93);
    background: var(--backing);
    box-shadow: 0 0 36px 28px var(--backing);
  }

  .understand {
    width: fit-content;
    margin-inline: auto !important;
  }

  .nowPiece {
    display: grid;
    justify-items: center;
    gap: 22px;
  }

  /* One screen, the piece and its caption spread evenly in it. */
  .nowPiece.spread {
    align-content: space-evenly;
    gap: 0;
    min-height: 100vh;
  }

  .nowCaption {
    margin: 0;
    color: color-mix(in oklch, var(--ink), transparent 38%);
    font-family: var(--font-geist-mono), monospace;
    font-size: 10px;
    letter-spacing: 0.08em;
    text-transform: uppercase;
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
    .introBody.introBody :global(.statement) {
      font-size: var(--text-size);
      line-height: var(--text-leading);
      text-align: center;
      text-wrap: balance;
    }

    /* Inside the #graph drawing, which is itself scaled down: 13px as seen. */
    .introBody.introBody :global(.macroBridge p) {
      font-size: 16px;
    }

    /* The all-caps lines: the hero eyebrow's size. */
    .introBody.introBody :global(p.description),
    .introBody.introBody :global(p.nowCaption),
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
