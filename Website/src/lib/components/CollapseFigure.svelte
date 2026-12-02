<script lang="ts">
  import { frame as perfFrame } from "$lib/local-perf";
  import { onMount } from "svelte";

  type Vec = [number, number, number];
  type Face = { points: Vec[]; shade: number; ring: number };

  const stages = [
    {
      label: "Triangle",
      caption: "Three points. The smallest shape that has an inside.",
    },
    {
      label: "Fan",
      caption: "More triangles around one shared point. Still flat.",
    },
    {
      label: "Collapse",
      caption: "Pull the shared point out of the plane. Every edge follows it.",
    },
    {
      label: "Close",
      caption: "A second point below. Nothing inside, but the solid is closed.",
    },
    {
      label: "Sphere",
      caption: "Enough rings between the two points, and it reads as round.",
    },
  ] as const;

  let stage = $state(0);
  let sides = $state(8);

  // Animated parameters, eased toward the stage's targets each frame.
  let shown = $state(1); // how many triangles of the fan are drawn
  let lift = $state(0); // how far the top point is pulled out, 0..1
  let close = $state(0); // how far the bottom point is pulled out, 0..1
  let round = $state(0); // 0 = one ring (bipyramid), 1 = full sphere
  let spin = $state(0.55);
  let tilt = $state(1.05);

  let reducedMotion = false;

  function targets(index: number) {
    return {
      shown: index === 0 ? 1 : sides,
      lift: index >= 2 ? 1 : 0,
      close: index >= 3 ? 1 : 0,
      round: index >= 4 ? 1 : 0,
      tilt: index <= 1 ? 1.05 : 0.42,
    };
  }

  onMount(() => {
    reducedMotion = window.matchMedia("(prefers-reduced-motion: reduce)").matches;
    let frame = 0;
    let last = performance.now();
    const step = (now: number) => {
      const dt = Math.min(0.05, (now - last) / 1000);
      last = now;
      const goal = targets(stage);
      const k = reducedMotion ? 1 : 1 - Math.exp(-dt * 4.5);
      shown += (goal.shown - shown) * k;
      lift += (goal.lift - lift) * k;
      close += (goal.close - close) * k;
      round += (goal.round - round) * k;
      tilt += (goal.tilt - tilt) * k;
      if (!reducedMotion && stage >= 2) spin += dt * 0.35;
      frame = perfFrame("figures/collapse", step);
    };
    frame = perfFrame("figures/collapse", step);
    return () => cancelAnimationFrame(frame);
  });

  // Rings of latitude between the two poles. With round = 0 there is one
  // ring (the flat rim); with round = 1 there are enough to read as a sphere.
  function rings(): { y: number; r: number }[] {
    const count = Math.max(1, Math.round(1 + round * 6));
    if (count === 1) return [{ y: 0, r: 1 }];
    const list = [];
    for (let i = 1; i <= count; i++) {
      const phi = (Math.PI * i) / (count + 1) - Math.PI / 2;
      list.push({ y: Math.sin(phi), r: Math.cos(phi) });
    }
    // Ease from the single rim toward true latitudes.
    return list.map((ring) => ({
      y: ring.y * round,
      r: 1 + (ring.r - 1) * round,
    }));
  }

  function ringPoint(ring: { y: number; r: number }, index: number, n: number): Vec {
    const a = (index / n) * Math.PI * 2;
    return [Math.cos(a) * ring.r, ring.y, Math.sin(a) * ring.r];
  }

  let faces = $derived.by(() => {
    const n = sides;
    const list: Face[] = [];
    const rs = rings();
    const top: Vec = [0, (rs.length > 1 ? 1 : 0.95) * lift, 0];
    const bottom: Vec = [0, -(rs.length > 1 ? 1 : 0.95) * close, 0];
    const visible = Math.min(n, shown);
    const topRing = rs[rs.length - 1];
    const bottomRing = rs[0];

    for (let i = 0; i < n; i++) {
      const fade = Math.max(0, Math.min(1, visible - i));
      if (fade <= 0) continue;
      list.push({
        points: [top, ringPoint(topRing, i + 1, n), ringPoint(topRing, i, n)],
        shade: fade,
        ring: rs.length,
      });
    }
    if (close > 0.01) {
      for (let i = 0; i < n; i++) {
        list.push({
          points: [bottom, ringPoint(bottomRing, i, n), ringPoint(bottomRing, i + 1, n)],
          shade: Math.min(1, close * 1.4),
          ring: 0,
        });
      }
    }
    for (let j = 0; j < rs.length - 1; j++) {
      for (let i = 0; i < n; i++) {
        const a = ringPoint(rs[j], i, n);
        const b = ringPoint(rs[j], i + 1, n);
        const c = ringPoint(rs[j + 1], i + 1, n);
        const d = ringPoint(rs[j + 1], i, n);
        list.push({ points: [a, c, b], shade: 1, ring: j + 1 });
        list.push({ points: [a, d, c], shade: 1, ring: j + 1 });
      }
    }
    return list;
  });

  function project(input: Vec): [number, number, number] {
    // Keep the solid centred as its points are pulled out.
    const p: Vec = [input[0], input[1] - (lift - close) * 0.47, input[2]];
    const cy = Math.cos(spin), sy = Math.sin(spin);
    const x1 = p[0] * cy - p[2] * sy;
    const z1 = p[0] * sy + p[2] * cy;
    const ct = Math.cos(tilt), st = Math.sin(tilt);
    const y2 = p[1] * ct - z1 * st;
    const z2 = p[1] * st + z1 * ct;
    const depth = 3.6 / (3.6 + z2);
    return [x1 * depth * 130, -y2 * depth * 130, z2];
  }

  let drawn = $derived.by(() =>
    faces
      .map((face) => {
        const pts = face.points.map(project);
        const z = (pts[0][2] + pts[1][2] + pts[2][2]) / 3;
        // Facing: sign of the projected area tells front from back.
        const area =
          (pts[1][0] - pts[0][0]) * (pts[2][1] - pts[0][1]) -
          (pts[2][0] - pts[0][0]) * (pts[1][1] - pts[0][1]);
        return {
          d: `M${pts.map((p) => `${p[0].toFixed(1)},${p[1].toFixed(1)}`).join("L")}Z`,
          z,
          front: area < 0,
          shade: face.shade,
        };
      })
      .sort((a, b) => b.z - a.z),
  );

  let apex = $derived(project([0, 0.95 * lift, 0]));
</script>

<figure class="collapseFigure">
  <div class="stageControls" role="tablist" aria-label="Collapse steps">
    {#each stages as item, index}
      <button
        type="button"
        role="tab"
        aria-selected={stage === index}
        class:active={stage === index}
        onclick={() => (stage = index)}
      >
        <span class="stepNumber">{index + 1}</span>{item.label}
      </button>
    {/each}
  </div>

  <svg viewBox="-200 -170 400 340" aria-hidden="true">
    {#each drawn as face}
      <path
        d={face.d}
        class:front={face.front}
        class:back={!face.front}
        style:opacity={face.shade}
      />
    {/each}
    {#if stage <= 2}
      <circle cx={apex[0]} cy={apex[1]} r="4" class="apex" />
    {/if}
  </svg>

  <figcaption>
    <span class="caption">{stages[stage].caption}</span>
    {#if stage >= 1}
      <label class="sides">
        <span>{sides} triangles per ring</span>
        <input type="range" min="3" max="24" step="1" bind:value={sides} />
      </label>
    {/if}
  </figcaption>
</figure>

<style>
  .collapseFigure {
    margin: 48px 0 56px;
    padding: 20px 20px 18px;
    border: 1px solid color-mix(in oklch, var(--ink), transparent 88%);
    border-radius: 14px;
    background: color-mix(in oklch, var(--range), white 96%);
  }

  .stageControls {
    display: flex;
    flex-wrap: wrap;
    justify-content: center;
    gap: 6px;
  }

  button {
    display: inline-flex;
    align-items: center;
    gap: 6px;
    padding: 6px 12px;
    border: 1px solid color-mix(in oklch, var(--ink), transparent 86%);
    border-radius: 999px;
    background: white;
    color: color-mix(in oklch, var(--ink), transparent 30%);
    font: inherit;
    font-size: 13px;
    cursor: pointer;
  }

  button.active {
    border-color: var(--range);
    color: var(--range);
  }

  .stepNumber {
    font-family: var(--mono, ui-monospace, monospace);
    font-size: 11px;
    opacity: 0.6;
  }

  svg {
    display: block;
    width: 100%;
    max-width: 460px;
    height: auto;
    margin: 12px auto 4px;
    overflow: visible;
  }

  path {
    stroke: var(--range);
    stroke-width: 1;
    stroke-linejoin: round;
  }

  path.front {
    fill: color-mix(in oklch, var(--range), transparent 82%);
  }

  path.back {
    fill: color-mix(in oklch, var(--range), transparent 94%);
    stroke-opacity: 0.35;
    stroke-dasharray: 3 3;
  }

  .apex {
    fill: var(--range);
  }

  figcaption {
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 12px;
    color: oklch(0.4 0.004 255);
    font-size: 14px;
  }

  .sides {
    display: inline-flex;
    align-items: center;
    gap: 10px;
    font-size: 12px;
    font-family: var(--mono, ui-monospace, monospace);
  }

  .sides input {
    accent-color: var(--range);
  }
</style>
