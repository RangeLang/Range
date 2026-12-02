<script lang="ts">
  // A code piece put back together out of the void: its words start far
  // apart, small, faint and plain, as the lexer left them, and as the piece
  // is scrolled up the window each finds its own place and its own colour.
  //
  // Scroll drives it through CSS alone (a view timeline), so there is no
  // script per frame. The words are only animated (and so only cost layers)
  // while the piece is near the window: before that they are out of sight,
  // and after it they are in place anyway. Without view timelines, or with reduced motion, the
  // piece is simply there, whole.
  import CodePiece from "$lib/components/CodePiece.svelte";
  import type { CodePieceName } from "$lib/code-pieces";
  import { highlightPiece } from "$lib/range-highlight";

  let { name, label }: { name: CodePieceName; label?: string } = $props();

  // Where each word waits is fixed by its order, so it never changes.
  const scattered = (index: number, salt: number) => {
    const value = Math.sin(index * 127.1 + salt * 311.7) * 43758.5453;
    return value - Math.floor(value);
  };

  let near = $state(false);

  function scatter(node: HTMLElement) {
    node.querySelectorAll<HTMLElement>(".codeLine > span").forEach((word, index) => {
      if (!word.textContent?.trim()) return;
      word.classList.add("word");
      word.style.setProperty("--from-x", `${((scattered(index, 1) - 0.5) * 64).toFixed(1)}vw`);
      word.style.setProperty("--from-y", `${((scattered(index, 2) - 0.5) * 70).toFixed(1)}vh`);
      word.style.setProperty("--late", `${(scattered(index, 3) * 14).toFixed(1)}%`);
    });
    const observer = new IntersectionObserver(([entry]) => {
      near = entry?.isIntersecting ?? false;
    }, { rootMargin: "25% 0px" });
    observer.observe(node);
    return { destroy: () => observer.disconnect() };
  }
</script>

<div class="rebuilt" class:near use:scatter>
  <CodePiece lines={highlightPiece(name)} {label} />
</div>

<style>
  @supports (animation-timeline: view()) {
    @media (prefers-reduced-motion: no-preference) {
      .rebuilt {
        view-timeline: --rebuilt block;
      }

      /* Always, so nothing moves when the animation comes and goes. */
      .rebuilt :global(.word) {
        display: inline-block;
        text-indent: 0;
        white-space: pre;
      }

      .rebuilt.near :global(.word) {
        animation:
          gather linear both,
          understand linear both;
        animation-timing-function: cubic-bezier(0.3, 0, 0.15, 1), linear;
        animation-timeline: --rebuilt, --rebuilt;
        animation-range:
          cover var(--late) cover calc(var(--late) + 32%),
          cover calc(var(--late) + 24%) cover calc(var(--late) + 34%);
      }
    }
  }

  @keyframes -global-gather {
    from {
      opacity: 0;
      transform: translate(var(--from-x), var(--from-y)) scale(0.4);
    }

    35% {
      opacity: 0.35;
    }

    to {
      opacity: 1;
      transform: none;
    }
  }

  @keyframes -global-understand {
    from {
      color: var(--role-plain);
    }
  }
</style>
