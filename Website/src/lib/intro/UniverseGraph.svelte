<script lang="ts">
  // A Gaussian density integrated along the line of sight is still Gaussian.
  // Convert optical depth into emitted light, with a wider, warmer outer haze.
  const falloff = Array.from({ length: 97 }, (_, i) => {
    const r = i / 96;
    const core = 4 * Math.exp(-95 * r * r);
    const haze = 0.85 * Math.exp(-8 * r * r);
    const warmth = haze / (core + haze);
    return {
      r,
      opacity: -Math.expm1(-core - haze),
      // SpaceBall inverts the ink: black is the brightest part of the star.
      ink: `rgb(${176 * warmth} ${82 * warmth} ${16 * warmth})`,
    };
  });
</script>

<svg viewBox="0 0 460 434" role="img" aria-label="A model universe. A planet orbits a star and a moon orbits the planet. The star has mass, radius and a luminous material with color and brightness.">
  <defs>
    <radialGradient id="star-light">
      {#each falloff as sample}
        <stop offset={sample.r} stop-color={sample.ink} stop-opacity={sample.opacity} />
      {/each}
    </radialGradient>
    <radialGradient id="planet-surface" cx=".18" cy=".62" r=".83">
      <stop stop-color="#173974" />
      <stop offset=".55" stop-color="#479eff" />
      <stop offset="1" stop-color="#bcfff8" />
    </radialGradient>
  </defs>

  <g class="orbits" transform="rotate(-16 197 170)">
    <ellipse cx="197" cy="170" rx="168" ry="60" />
    <ellipse cx="365" cy="170" rx="53" ry="22" />
  </g>
  <path class="links" d="M230 42L197 170 M230 42L358.5 123.7
    M197 170L73 292 M197 170L170 308 M197 170L322 279
    M322 279L254 378 M322 279L386 378" />

  <circle class="node" cx="230" cy="42" r="4" />
  <text class="type" x="230" y="26">Universe</text>

  <circle cx="197" cy="170" r="96" fill="url(#star-light)" />
  <text class="type" x="197" y="135">Star</text>

  <circle cx="358.5" cy="123.7" r="10" fill="url(#planet-surface)" />
  <text class="type" x="370" y="169">Planet</text>
  <circle cx="409.5" cy="109.1" r="4" fill="currentColor" />
  <text x="409" y="85">Moon</text>

  <circle class="node" cx="73" cy="292" r="3" />
  <text x="73" y="316">mass</text>
  <circle class="node" cx="170" cy="308" r="3" />
  <text x="170" y="332">radius</text>
  <circle cx="322" cy="279" r="24" fill="url(#star-light)" />
  <text class="type" x="322" y="261">LuminousMaterial</text>
  <circle class="node" cx="254" cy="378" r="3" />
  <text x="254" y="402">color</text>
  <circle class="node" cx="386" cy="378" r="3" />
  <text x="386" y="402">brightness</text>
</svg>

<style>
  svg {
    display: block;
    width: min(96vw, 82svh, 660px);
    margin-inline: auto;
    font: 14px var(--font-geist-mono), monospace;
    text-anchor: middle;
  }
  .orbits, .links {
    fill: none;
    stroke: var(--range);
    stroke-width: 1;
    stroke-opacity: 0.58;
  }
  .links { stroke-dasharray: 2 4; }
  .node { fill: var(--range); }
  text {
    fill: currentColor;
    paint-order: stroke;
    stroke: var(--paper);
    stroke-width: 4px;
    stroke-linejoin: round;
  }
  .type { font-weight: 600; }
</style>
