import { dev } from "$app/environment";
import { isProductionHiddenPath, isSearchPrivatePath } from "$lib/seo";
import type { Handle } from "@sveltejs/kit";
import { appendFile, mkdir, readFile } from "node:fs/promises";

// The local preview's performance telemetry (RANGE_LOCAL_PREVIEW=1 only):
// /__perf/agent.js is the measuring script every local page loads first;
// POST /__perf appends its records to .local-perf/samples.jsonl. Requests
// from anywhere but this machine are refused. Without the variable none of
// this answers and pages carry no script.
async function localPerf(event: Parameters<Handle>[0]["event"]): Promise<Response | undefined> {
  const { pathname } = event.url;
  if (pathname !== "/__perf" && pathname !== "/__perf/agent.js") return undefined;
  const address = event.getClientAddress();
  if (!["127.0.0.1", "::1", "::ffff:127.0.0.1"].includes(address)) {
    return new Response("Not found", { status: 404 });
  }
  if (pathname === "/__perf/agent.js") {
    const script = await readFile(`${process.cwd()}/scripts/local-perf-agent.js`, "utf8");
    return new Response(script, {
      headers: { "Content-Type": "text/javascript; charset=utf-8", "Cache-Control": "no-store" },
    });
  }
  if (event.request.method !== "POST") return new Response("Method not allowed", { status: 405 });
  const body = await event.request.text();
  if (body.length > 200_000) return new Response("Too large", { status: 413 });
  const record = JSON.parse(body);
  await mkdir(`${process.cwd()}/.local-perf`, { recursive: true });
  await appendFile(`${process.cwd()}/.local-perf/samples.jsonl`, JSON.stringify(record) + "\n");
  return new Response(null, { status: 204 });
}

export const handle: Handle = async ({ event, resolve }) => {
  if (process.env.RANGE_LOCAL_PREVIEW === "1") {
    const answer = await localPerf(event);
    if (answer) return answer;
  }
  if (!dev && isProductionHiddenPath(event.url.pathname)) {
    return new Response("Not found", {
      status: 404,
      headers: {
        "Content-Type": "text/plain; charset=utf-8",
        "X-Robots-Tag": "noindex, nofollow",
        "Cache-Control": "no-store",
      },
    });
  }
  // The local preview marks its pages, so local-only tools (the song's key
  // overlay) can show; visitors' pages never carry the mark.
  const localPreview = process.env.RANGE_LOCAL_PREVIEW === "1";
  const response = await resolve(event, {
    transformPageChunk: localPreview
      ? ({ html }) =>
          html
            .replace("<html", "<html data-range-local-preview")
            .replace("<head>", '<head>\n    <script src="/__perf/agent.js"></script>')
      : undefined,
  });
  const headers = new Headers(response.headers);
  if (response.status >= 400 || isSearchPrivatePath(event.url.pathname)) {
    headers.set("X-Robots-Tag", "noindex, nofollow");
  }
  // The local preview (started with RANGE_LOCAL_PREVIEW=1) never lets a
  // browser keep a page: a normal reload always gets the newest build.
  if (process.env.RANGE_LOCAL_PREVIEW === "1" && headers.get("content-type")?.includes("text/html")) {
    headers.set("Cache-Control", "no-store");
  }

  return new Response(response.body, {
    status: response.status,
    statusText: response.statusText,
    headers,
  });
};
