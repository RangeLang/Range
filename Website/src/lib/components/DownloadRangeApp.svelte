<script lang="ts">
  // The macOS app is not offered yet: the language is still taking shape.
  import { Link } from "sveltely";
  import GithubIcon from "./GithubIcon.svelte";
  import { githubUrl } from "$lib/benchmarks";
  import { getIntroduction } from "$lib/intro/introduction";

  // In the introduction, the ball of space closes as this comes to the middle.
  const places = getIntroduction()?.places;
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
</section>

<style>
  section {
    display: grid;
    justify-items: center;
    align-self: center;
    gap: clamp(24px, 4vw, 36px);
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
