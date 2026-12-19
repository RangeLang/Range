import { defineConfig } from "vite";
import { sveltekit } from "@sveltejs/kit/vite";
import { fileURLToPath } from "node:url";
import { existsSync } from "node:fs";

const macDownload = "/downloads/Range-macOS-arm64.zip";

const sveltelyRoot = fileURLToPath(
  new URL("./src/lib/frameworks/sveltely/", import.meta.url),
);
const sveltelyEntry = fileURLToPath(
  new URL("./src/lib/frameworks/sveltely/index.js", import.meta.url),
);
const sveltelyStyles = fileURLToPath(
  new URL("./src/lib/frameworks/sveltely/style.css", import.meta.url),
);

// macOS Seatbelt blocks FSEvents, so Codex previews need polling for HMR.
const isCodexSeatbeltSandbox = process.env.CODEX_SANDBOX === "seatbelt";

export default defineConfig({
  define: {
    __RANGE_MAC_DOWNLOAD__: JSON.stringify(
      existsSync(new URL(`./public${macDownload}`, import.meta.url)) ? macDownload : "",
    ),
  },
  resolve: {
    preserveSymlinks: true,
    alias: [
      { find: "sveltely/style.css", replacement: sveltelyStyles },
      { find: /^sveltely$/, replacement: sveltelyEntry },
    ],
    dedupe: ["svelte"],
  },
  optimizeDeps: {
    exclude: ["sveltely"],
  },
  ssr: {
    noExternal: ["sveltely"],
  },
  server: {
    ...(isCodexSeatbeltSandbox
      ? { watch: { useFsEvents: false, usePolling: true } }
      : {}),
    fs: {
      allow: ["..", sveltelyRoot],
    },
  },
  // RANGE_PERF_MAPS=1 (local builds for the performance telemetry only):
  // source maps beside the chunks, unreferenced, to name the code in samples.
  build: process.env.RANGE_PERF_MAPS === "1" ? { sourcemap: "hidden" } : {},
  plugins: [sveltekit()],
});
