<script module lang="ts">
  // One floating piece of Range source, in the enum figure's presentation:
  // large mono lines, keywords in the Range colour, the running line lit and
  // nudged right. Every code piece on the intro page uses this, only sized
  // differently, so they read as one family.

  export type CodeToken = {
    text: string;
    kind: "keyword" | "macro" | "string" | "plain" | "chip" | "number";
    // For a chip token: whether its value is showing yet, and a number to
    // roll to (with Sveltely's AnimatedNumber) instead of plain text.
    shown?: boolean;
    value?: number;
    // Lit as the running part of a partly lit line.
    lit?: boolean;
    // For a number token: shown in the accent colour.
    accent?: boolean;
    // Already run in this call: shown half lit, less than the running part.
    done?: boolean;
    // What this token is (a role in the shared colours table).
    role?: string;
    // The token declares its name: the role's declaration colour and weight.
    declaration?: boolean;
    // How deep the declaration is (0 at the top level).
    depth?: number;
    // For a lit token: 1 at full colour, easing to 0 (the unreached grey).
    fade?: number;
    // Lights in turn with its neighbours, one beat each (CSS-timed), for
    // pieces no transport drives.
    beat?: number;
    beats?: number;
  };

  export type CodeLine = {
    indent: number;
    tokens: CodeToken[];
    active?: boolean;
    // When set, only the tokens marked lit take the Range colour.
    partial?: boolean;
    // Greyed out until execution reaches it.
    dim?: boolean;
    // 0 to 1: a smooth highlight, for a band that glides across lines.
    glow?: number;
    // Lines that join a CSS-timed sweep (used where no transport drives it).
    swept?: boolean;
    skipped?: boolean;
    chip?: string;
    chipShown?: boolean;
  };

  const keywordPattern = /("[^"]*")|(@[A-Za-z]+)|\b(let|state|return|enum|case|function|construct|switch)\b/g;

  export function highlightRange(line: string): CodeToken[] {
    const tokens: CodeToken[] = [];
    let last = 0;
    for (const match of line.matchAll(keywordPattern)) {
      const index = match.index ?? 0;
      if (index > last) tokens.push({ text: line.slice(last, index), kind: "plain" });
      tokens.push({
        text: match[0],
        kind: match[1] ? "string" : match[2] ? "macro" : "keyword",
      });
      last = index + match[0].length;
    }
    if (last < line.length) tokens.push({ text: line.slice(last), kind: "plain" });
    return tokens;
  }

  export function codeLines(source: readonly string[]): CodeLine[] {
    return source.map((line) => ({
      indent: line.length - line.trimStart().length,
      tokens: highlightRange(line.trimStart()),
    }));
  }
</script>

<script lang="ts">
  import { AnimatedNumber } from "$lib/frameworks/sveltely";
  import RollingNumber from "$lib/components/RollingNumber.svelte";
  import { roleVariables } from "$lib/range-render";

  let {
    lines,
    size = 0.75,
    label,
    caption,
    eyebrow,
    footer,
    breath = 0,
    plain = false,
    sound,
  }: {
    lines: CodeLine[];
    // Every piece on the page uses the default: the enum's size as George
    // last saw it (three quarters of the enum's first size).
    size?: number;
    label?: string;
    caption?: string;
    // An eyebrow: a small line above the code, made of tokens so it can
    // hold rolling numbers (the function pieces' call).
    eyebrow?: CodeToken[];
    footer?: string;
    // 0 to 1: lets the running line breathe with a sound (the function hum).
    breath?: number;
    // Every token in plain ink, without role colours.
    plain?: boolean;
    // Reserved for later: each piece may get its own pattern sound. Unused
    // for now; the enum's split and the function's hum live in the rhythm.
    sound?: unknown;
  } = $props();
</script>

<div
  data-perf-section="code"
  class="codePiece"
  class:plainPiece={plain}
  style={`--size: ${size}; --breath: ${breath.toFixed(4)}`}
  aria-label={label}
>
  {#if eyebrow !== undefined}
    <div class="codeEyebrow">{#each eyebrow as token}{#if token.kind === "number" && token.value !== undefined}<span class="codeNumber" class:accentNumber={token.accent} class:hiddenNumber={token.shown === false}><RollingNumber value={token.value} /></span>{:else}<span class={`token-${token.kind}`}>{token.text}</span>{/if}{/each}</div>
  {:else if caption !== undefined}
    <div class="codeCaption">{caption}</div>
  {/if}
  <div class="codeDeclaration">
    {#each lines as line, lineIndex}
      <div
        class="codeLine"
        class:activeCodeLine={line.active}
        class:partialCodeLine={line.partial}
        class:dimCodeLine={line.dim}
        class:sweptCodeLine={line.swept}
        class:skippedCodeLine={line.skipped}
        style={`--indent: ${line.indent / 4}; --glow: ${(line.glow ?? 0).toFixed(3)}; --line: ${lineIndex}`}
      >{#each line.tokens as token}{#if token.kind === "chip"}<span class="codeChip inlineChip" class:numberChip={token.value !== undefined} class:shownCodeChip={token.shown}>{#if token.value !== undefined}<AnimatedNumber value={token.value} />{:else}{token.text}{/if}</span>{:else}<span class={`token-${token.kind}`} class:roleToken={token.role !== undefined} class:litToken={token.lit} class:doneToken={token.done && !token.lit} class:beatToken={token.beat !== undefined} style={[token.role ? roleVariables(token.role, token.declaration, token.depth) : "", token.beat !== undefined ? `--beat: ${token.beat}; --beats: ${token.beats ?? 1}` : "", token.fade !== undefined ? `--fade: ${token.fade.toFixed(3)}` : ""].filter(Boolean).join("; ") || undefined}>{token.text}</span>{/if}{/each}{#if line.chip !== undefined}<span class="codeChip" class:shownCodeChip={line.chipShown}>{line.chip}</span>{/if}</div>
    {/each}
  </div>
  {#if footer !== undefined}
    <div class="codeFooter">{footer || " "}</div>
  {/if}
</div>

<style>
  .codePiece.plainPiece .roleToken {
    color: var(--ink);
    font-weight: inherit;
    font-style: normal;
  }

  .codePiece {
    --unreached: #b4b8be;
    width: fit-content;
    max-width: 100%;
    text-align: left;
    font-family: var(--font-geist-mono), monospace;
  }

  .codeDeclaration {
    display: grid;
    gap: 0.16em;
    font-size: max(13px, calc(clamp(24px, min(4.4vw, 7.2svh), 68px) * var(--size)));
    font-weight: 500;
    letter-spacing: -0.07em;
    line-height: 1.15;
    color: var(--ink);
    transform-origin: 0 50%;
  }

  .codeLine {
    min-width: 0;
    padding-left: calc(var(--indent) * 1.7ch + 1.7ch);
    text-indent: -1.7ch;
    white-space: pre-wrap;
    overflow-wrap: anywhere;
    /* Colour changes are instant: a highlight is full on its trigger and
       its ease-out is computed on the audio clock, not by a transition. */
    transition:
      opacity 300ms ease,
      transform 160ms cubic-bezier(0.22, 1, 0.36, 1);
  }

  .codeLine {
    color: color-mix(in oklch, var(--range) calc(var(--glow) * 100%), var(--ink));
    transform: translateX(calc(var(--glow) * 0.5em));
  }

  /* A strum timed in CSS (12 beats of 0.6 s): each swept line flashes in
     quick succession, 60 ms apart, then glows softly and fades over about
     five beats; the cycle then rests. */
  .codeLine.sweptCodeLine {
    animation: codeStrum 7.2s linear infinite;
    animation-delay: calc((var(--line) - 1) * 0.06s);
  }

  @keyframes codeStrum {
    0%,
    100% {
      color: var(--ink);
      transform: none;
    }

    0.6% {
      color: var(--range);
      transform: translateX(0.5em);
    }

    4% {
      color: color-mix(in oklch, var(--range) 45%, var(--ink));
      transform: translateX(0.2em);
    }

    42% {
      color: var(--ink);
      transform: none;
    }
  }

  .codeLine.activeCodeLine {
    color: var(--range);
    transform: translateX(0.5em);
    /* Only a breathing piece glows; at rest the shadow is fully clear, so it
       never tints the greyed parts of the line. */
    text-shadow: 0 0 calc(var(--breath) * 18px)
      color-mix(in oklch, var(--range) calc(var(--breath) * 50%), transparent);
  }

  /* Role colours, from Editor/Highlighting/colors.json. A glowing line blends toward the
     Range blue; an active line (not stepped by parts) lights in blue. */
  .roleToken {
    color: color-mix(in oklch, var(--range) calc(var(--glow, 0) * 100%), var(--token-color));
  }

  .codeLine.activeCodeLine:not(.partialCodeLine) .roleToken {
    color: var(--range);
  }

  /* Three looks for a stepped body. Unreached: one quiet grey for every
     token, normal weight. Lit (the path this call has taken): the role's own
     colour and weight. Fading (after the return): the role colour easing
     into the unreached grey by the next call (--fade from 1 to 0). */
  .codeLine.dimCodeLine .roleToken {
    color: var(--unreached);
    font-weight: 400 !important;
    font-style: normal !important;
  }

  .codeLine.dimCodeLine .roleToken.litToken {
    color: color-mix(in oklch, var(--token-color) calc(var(--fade, 1) * 100%), var(--unreached));
    /* The weight eases back with the colour (500 lit, 400 unreached): it used
       to stay heavy through the fade and drop in one frame at the next call. */
    font-weight: calc(400 + 100 * var(--fade, 1)) !important;
    font-style: unset !important;
  }

  .codeLine.activeCodeLine.partialCodeLine {
    color: var(--ink);
  }

  /* A body flushed grey: every token, keywords too, until reached. */
  .codeLine.dimCodeLine,
  .codeLine.dimCodeLine.activeCodeLine.partialCodeLine,
  .codeLine.dimCodeLine .token-keyword,
  .codeLine.dimCodeLine .token-string,
  .codeLine.dimCodeLine .token-macro {
    color: color-mix(in oklch, var(--ink), transparent 62%);
  }

  .codeLine.dimCodeLine .doneToken {
    color: color-mix(in oklch, var(--range) 55%, color-mix(in oklch, var(--ink), transparent 40%));
  }

  .codeLine.dimCodeLine .litToken,
  .litToken {
    color: var(--range);
  }

  /* A lit token without a role (plain text) fades the same way. */
  .codeLine.dimCodeLine .litToken:not(.roleToken) {
    color: color-mix(in oklch, var(--range) calc(var(--fade, 1) * 100%), var(--unreached));
  }

  /* Each beat token is lit for one 0.6 s beat in turn. */
  .beatToken {
    animation: codeBeat calc(var(--beats) * 0.6s) step-end infinite;
    animation-delay: calc(var(--beat) * 0.6s);
  }

  @keyframes codeBeat {
    0% {
      color: var(--range);
    }

    25% {
      color: inherit;
    }
  }

  .codeLine.skippedCodeLine {
    opacity: 0.3;
  }

  .token-keyword {
    color: var(--range);
  }

  .token-macro {
    color: oklch(0.7 0.16 295);
  }

  .token-string {
    color: color-mix(in oklch, currentColor, transparent 35%);
  }

  .codeChip {
    display: inline-block;
    margin-left: 0.8ch;
    padding: 0 0.45ch;
    border-radius: 0.25em;
    color: var(--range);
    background: color-mix(in oklch, var(--range), transparent 88%);
    letter-spacing: -0.03em;
    text-indent: 0;
    opacity: 0;
    transition: opacity 400ms cubic-bezier(0.16, 1, 0.3, 1);
  }

  .codeChip.inlineChip {
    margin: 0 0.35ch;
  }

  /* Rolling numbers keep one width, so nothing shifts as they change. */
  .codeChip.numberChip {
    min-width: 2.4ch;
    text-align: right;
    font-variant-numeric: tabular-nums;
  }

  .codeChip.shownCodeChip {
    opacity: 1;
  }

  .codeCaption,
  .codeFooter {
    min-height: 1.5em;
    font-size: max(12px, calc(clamp(24px, min(4.4vw, 7.2svh), 68px) * var(--size) * 0.62));
    letter-spacing: -0.02em;
    white-space: pre-wrap;
    overflow-wrap: anywhere;
  }

  .codeNumber {
    display: inline-block;
    transition: opacity 300ms ease;
  }

  .codeNumber.accentNumber {
    margin-left: 2ch;
    color: var(--range);
  }

  .codeNumber.hiddenNumber {
    opacity: 0;
  }

  .codeCaption {
    margin-bottom: 1.1em;
    color: color-mix(in oklch, var(--ink), transparent 35%);
  }

  /* The eyebrow: a small description line above the code, about a third of
     the code's size, close above it. Fixed-width digits, so the rolling
     numbers never shift the line. */
  .codeEyebrow {
    min-height: 1.4em;
    margin-bottom: 0.7em;
    font-size: max(11px, calc(clamp(24px, min(4.4vw, 7.2svh), 68px) * var(--size) * 0.36));
    font-variant-numeric: tabular-nums;
    letter-spacing: 0;
    white-space: pre-wrap;
    overflow-wrap: anywhere;
    color: color-mix(in oklch, var(--ink), transparent 35%);
  }

  .codeFooter {
    margin-top: 1.1em;
    color: var(--range);
  }

  @media (prefers-reduced-motion: reduce) {
    .codeLine,
    .codeChip {
      transition: none;
    }

    .codeLine.sweptCodeLine,
    .beatToken {
      animation: none;
    }
  }
</style>
