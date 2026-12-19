<script lang="ts">
  // A local preview: the video's closing "Range", drawn with the 404 page's
  // shader text, in black on white.
  import RangeTitle from "$lib/components/RangeTitle.svelte";
</script>

<svelte:head>
  <title>Range card preview</title>
  <meta name="robots" content="noindex" />
</svelte:head>

<section class="card">
  <h1 aria-label="Range" oncopy={(event) => event.preventDefault()}>
    <RangeTitle text="Range" base="dark" effect="sphere" sound={false} />
  </h1>
</section>

<style>
  :global(html:has(.card)),
  :global(body:has(.card)) {
    background: white;
  }

  .card {
    display: grid;
    min-height: 100svh;
    place-items: center;
    overflow: hidden;
    background: white;
    color: black;
  }

  h1 {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    margin: 0;
    font-size: clamp(6rem, 22vw, 22rem);
    font-weight: 850;
    letter-spacing: 0;
    line-height: 0.68;
    text-rendering: geometricPrecision;
    user-select: none;
    -webkit-user-select: none;
  }
</style>
