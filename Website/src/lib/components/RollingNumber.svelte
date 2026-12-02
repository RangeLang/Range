<script lang="ts">
  // A rolling number, like an odometer: each digit is a column of 0 to 9
  // that slides to its new digit, so a change rolls rather than counts. The
  // width stays fixed (a sign slot plus `digits` columns), so nothing around
  // it shifts as the value changes.

  let {
    value,
    digits = 2,
  }: {
    value: number;
    digits?: number;
  } = $props();

  const magnitude = $derived(Math.abs(Math.round(value)));
  const columns = $derived(
    Array.from({ length: digits }, (_, index) => {
      const place = digits - 1 - index;
      const digit = Math.floor(magnitude / 10 ** place) % 10;
      // Leading zeros stay hidden; the last column always shows.
      const shown = place === 0 || magnitude >= 10 ** place;
      return { digit, shown };
    }),
  );
</script>

<span class="rolling" aria-label={String(Math.round(value))}>
  <span class="sign" class:negative={value < 0} aria-hidden="true">-</span>
  {#each columns as column}
    <span class="column" class:hidden={!column.shown} aria-hidden="true">
      <span class="strip" style={`--digit: ${column.digit}`}>
        {#each [0, 1, 2, 3, 4, 5, 6, 7, 8, 9] as digit}
          <span>{digit}</span>
        {/each}
      </span>
    </span>
  {/each}
</span>

<style>
  /* One line tall, sitting on the text's baseline; hidden leading digits
     and the sign take no width, sliding in and out as the count changes. */
  .rolling {
    display: inline-flex;
    height: 1em;
    line-height: 1;
    vertical-align: 0.01em;
    font-variant-numeric: tabular-nums;
  }

  .sign {
    display: inline-block;
    width: 0;
    overflow: hidden;
    opacity: 0;
    transition: width 300ms ease, opacity 300ms ease;
  }

  .sign.negative {
    width: 1ch;
    opacity: 1;
  }

  .column {
    display: inline-block;
    width: 1ch;
    height: 1em;
    overflow: hidden;
    transition: width 300ms ease, opacity 300ms ease;
  }

  .column.hidden {
    width: 0;
    opacity: 0;
  }

  .strip {
    display: flex;
    flex-direction: column;
    transform: translateY(calc(var(--digit) * -1em));
    transition: transform 560ms cubic-bezier(0.22, 1, 0.36, 1);
  }

  .strip > span {
    height: 1em;
    line-height: 1;
    text-align: center;
  }

  @media (prefers-reduced-motion: reduce) {
    .strip,
    .sign,
    .column {
      transition: none;
    }
  }
</style>
