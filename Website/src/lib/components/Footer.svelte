<script lang="ts">
  import { HStack } from "sveltely";
</script>

<range-site-footer>
  <footer>
    <HStack as="a" href="/" aria-label="Range homepage" spacing={8} alignment="center" maxWidth="100%" lineHeight={1.35} balance>
      <span>Range</span>
      <range-scale
        class="footerScale"
        standalone
        orientation="horizontal"
        rest-position="0.5"
        endpoint-gap="0"
        endpoint-gap-end="0"
        division-base="3"
        division-levels="2"
        mark-length="9"
        mark-thickness="0.45"
        aria-label="Interactive Range scale separator"
      ></range-scale>
      <span>An applied programming language</span>
    </HStack>
  </footer>
</range-site-footer>

<style>
  span {
    display: inline-flex;
    min-height: 20px;
    align-items: center;
  }

  .footerScale {
    width: 72px;
    height: 20px;
    flex: 0 0 72px;
    align-self: center;
    color: currentColor;
    --ink: currentColor;
  }
</style>
