<script lang="ts">
  // How to get Range and run a first program: the commands as they are run,
  // and what the program prints. Every one of them works from a fresh clone;
  // try them again before changing any. The program is try/Mandelbrot.range,
  // and try/Mandelbrot.txt is what the compiler's program printed for it.
  import { githubUrl } from "$lib/benchmarks";
  import program from "$lib/try/Mandelbrot.range?raw";
  import printed from "$lib/try/Mandelbrot.txt?raw";

  const steps = [
    { does: "Get Range", command: `git clone --depth 1 -b development ${githubUrl}\ncd Range` },
    { does: "Build it, about ten seconds", command: "./Language/Compiler/Tools/build-range ./range" },
    { does: "Write a program", command: `cat > Mandelbrot.range <<'END'\n${program.trim()}\nEND` },
    { does: "Run it", command: "./range run Mandelbrot.range" },
  ];

  let copied = $state(-1);
  let timer: ReturnType<typeof setTimeout> | undefined;
  async function copy(index: number) {
    try {
      await navigator.clipboard.writeText(`${steps[index]!.command}\n`);
    } catch {
      return;
    }
    copied = index;
    clearTimeout(timer);
    timer = setTimeout(() => (copied = -1), 1600);
  }
</script>

<section class="tryRange" aria-labelledby="try-range">
  <p class="statement" id="try-range">Now run one yourself.</p>
  <p class="needs">On a Mac with Apple silicon, for now, with Apple's command line tools (<code>xcode-select --install</code>).</p>
  <ol>
    {#each steps as step, index}
      <li>
        <div class="does">
          <span>{step.does}</span>
          <button onclick={() => copy(index)} aria-label={`Copy: ${step.does}`}>{copied === index ? "Copied" : "Copy"}</button>
        </div>
        <pre><code>{step.command}</code></pre>
      </li>
    {/each}
    <li>
      <div class="does"><span>It prints</span></div>
      <pre class="printed"><code>{printed.trimEnd()}</code></pre>
    </li>
    <li>
      <div class="does"><span>Change it</span></div>
      <p class="change">Open <code>Mandelbrot.range</code>, set <code>zoom: 9.0</code>, <code>centerX: -0.16</code> and <code>centerY: 1.03</code>, and run it again.</p>
    </li>
  </ol>
</section>

<style>
  .tryRange {
    width: 100%;
    max-width: 660px;
    margin-inline: auto;
    text-align: left;
  }

  .tryRange .needs.needs {
    margin: 10px 0 0;
    color: var(--muted);
    font-family: var(--font-range-sans);
    font-size: 13px;
    line-height: 1.6;
    text-align: center;
  }

  .needs code {
    font-size: 12px;
    white-space: nowrap;
  }

  ol {
    display: grid;
    gap: 26px;
    margin: 44px 0 0;
    padding: 0;
    list-style: none;
  }

  li {
    min-width: 0;
  }

  .does {
    display: flex;
    align-items: baseline;
    justify-content: space-between;
    color: var(--ink);
    font-family: var(--font-range-sans);
    font-size: 14px;
    font-weight: 550;
  }

  button {
    padding: 6px 0 6px 12px;
    border: 0;
    background: none;
    color: var(--muted);
    font-family: var(--font-geist-mono), monospace;
    font-size: 12px;
    cursor: pointer;
  }

  button:hover,
  button:focus-visible {
    color: var(--ink);
  }

  pre {
    margin: 6px 0 0;
    padding: 14px 16px;
    overflow-x: auto;
    border: 0;
    border-radius: 10px;
    background: oklch(0.972 0.003 255);
    color: var(--ink);
    font-family: var(--font-geist-mono), monospace;
    font-size: 13px;
    line-height: 1.65;
    white-space: pre;
  }

  /* What it printed: all of it in view, however narrow the window. */
  pre.printed {
    padding: 14px 12px;
    overflow: hidden;
    font-size: min(13px, calc((100vw - 80px) / 44));
    line-height: 1.25;
    text-align: center;
  }

  .tryRange .change.change {
    margin: 6px 0 0;
    color: var(--muted);
    font-family: var(--font-range-sans);
    font-size: 14px;
    line-height: 1.6;
    text-align: left;
  }

  .change code {
    color: var(--ink);
    font-size: 13px;
    white-space: nowrap;
  }
</style>
