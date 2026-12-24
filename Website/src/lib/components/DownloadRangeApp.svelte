<script lang="ts">
  // The macOS app is not offered yet: the language is still taking shape.
  import { Check, Copy } from "@lucide/svelte";
  import { Link } from "sveltely";
  import GithubIcon from "./GithubIcon.svelte";
  import { githubUrl } from "$lib/benchmarks";
  import { getIntroduction } from "$lib/intro/introduction";

  // In the introduction, the ball of space closes as this comes to the middle.
  const places = getIntroduction()?.places;

  const commands = `git clone --depth 1 ${githubUrl}
cd Range
Range/Compiler/Tools/build-range
.build/range run Examples/Galaxy`;

  let lines: HTMLElement;
  let copied = $state(false);
  let timer: ReturnType<typeof setTimeout> | undefined;
  async function copy() {
    try {
      await navigator.clipboard.writeText(commands);
    } catch {
      getSelection()?.selectAllChildren(lines);
      return;
    }
    copied = true;
    clearTimeout(timer);
    timer = setTimeout(() => (copied = false), 1600);
  }
</script>

<section id="download" aria-labelledby="get-range" {@attach places?.at("download")}>
  <h2 id="get-range">Get Range</h2>
  <img class="appIcon" src="/range-app.png" width="134" height="134" alt="" />
  <div class="actions">
    <Link
      href={githubUrl}
      target="_blank"
      rel="noreferrer"
      aria-label="Open the Range repository on GitHub"
      minHeight={44}
      paddingY={0}
      paddingX="clamp(14px, 5vw, 22px)"
      color="var(--ink)"
      fontWeight={550}
      hoverOpacity={0.65}
    >
      <GithubIcon />
      <span>GitHub</span>
    </Link>
  </div>
  <div class="terminal" role="group" aria-label="Try Range from the Terminal">
    <div class="lines">
      <pre bind:this={lines}><code>{commands}</code></pre>
      <button type="button" aria-label={copied ? "Copied" : "Copy the four lines"} onclick={copy}>
        {#if copied}<Check size={15} />{:else}<Copy size={15} />{/if}
      </button>
    </div>
    <p>macOS 14 or later · Apple silicon</p>
  </div>
</section>

<style>
  section {
    display: grid;
    justify-items: center;
    align-self: center;
    gap: 24px;
    max-width: 100%;
    margin: 0 auto 36px;
    text-align: center;
    font: 14px/1.55 var(--font-range-sans);
    color: var(--muted, var(--ink));
  }

  .appIcon {
    width: calc(0.8 * clamp(136px, 32vw, 168px));
    max-width: 100%;
    height: auto;
  }

  .actions {
    --link-font-size: 15px;
    --link-line-height: 1.3;
    --link-gap: 8px;
    --sveltely-icon-size: 18px;
    display: flex;
    align-items: center;
    justify-content: center;
  }

  .actions :global([role="separator"]) {
    margin-block: 12px;
  }

  .terminal {
    display: grid;
    justify-items: center;
    gap: 14px;
    max-width: 100%;
    margin-top: -20px; /* the link's own height leaves room already */
  }

  /* One click marks all four lines. On a narrow window the letters get
     smaller: the longest line, 54 letters of 0.6em, always fits in the box. */
  .terminal pre {
    margin: 0;
    padding: 14px 16px;
    border-radius: 10px;
    background: oklch(0.972 0.003 255);
    color: var(--ink);
    font: min(13px, calc((100vw - 60px) / 33)) / 1.65 var(--font-geist-mono), monospace;
    letter-spacing: 0;
    text-align: left;
    white-space: pre;
    -webkit-user-select: all;
    user-select: all;
  }

  .terminal code { font: inherit; }

  /* In the corner beside the short lines: the first one takes the whole width. */
  .lines {
    position: relative;
    max-width: 100%;
  }

  .lines button {
    position: absolute;
    right: 0;
    bottom: 0;
    display: grid;
    place-items: center;
    width: 44px;
    height: 44px;
    padding: 0;
    border: 0;
    background: none;
    color: var(--muted);
    cursor: pointer;
  }

  .lines button:hover,
  .lines button:focus-visible {
    color: var(--ink);
  }

  /* By its id, as the essay has a size of its own for every paragraph. */
  #download p {
    margin: 0;
    color: var(--muted);
    font-size: min(11px, calc((100vw - 60px) / 35));
    line-height: 1.5;
  }

  #download > h2 {
    margin: 0;
    color: var(--ink);
    font: 500 clamp(26px, 4.5vw, 36px)/1.2 var(--font-range-serif);
    letter-spacing: -0.035em;
    text-align: center;
  }
  #download > .preview {
    margin: 0;
    text-align: center;
    text-wrap: balance;
    max-width: 52ch;
    font-size: 11px;
    line-height: 1.5;
    color: oklch(0.52 0.015 255);
  }

  .preview strong { font-weight: 550; }
</style>
