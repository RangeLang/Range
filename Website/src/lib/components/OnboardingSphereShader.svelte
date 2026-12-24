<script lang="ts">
  import type { ComponentProps } from "svelte";
  import SkyShader from "$lib/components/SkyShader.svelte";

  let {
    fullBleed = false,
    ...props
  }: ComponentProps<typeof SkyShader> = $props();
</script>

<SkyShader {fullBleed} {...props} />
