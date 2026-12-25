import { afterAll, beforeAll, describe, expect, test } from "bun:test";
import { createHash } from "node:crypto";
import { readFile } from "node:fs/promises";
import { resolve } from "node:path";
import { allPosts } from "../src/lib/posts";
import {
  homepageDescription,
  homepageTitle,
  indexableSeoPages,
  repositoryUrl,
} from "../src/lib/seo";

const expectedPaths = ["/", "/introduction"];

// Shelved or not out yet: in the source, but no visitor can open them.
const closedPaths = [
  "/benchmarks",
  "/benchmarks/constructs",
  "/benchmarks.json",
  "/posts",
  "/posts/class-v-struct",
  "/features/macros/codability-under-100",
  "/design-knots",
  "/performance",
  "/__preview/text-shader",
];

const port = 45_000 + (process.pid % 1_000);
const origin = `http://127.0.0.1:${port}`;
let server: ReturnType<typeof Bun.spawn>;

beforeAll(async () => {
  server = Bun.spawn([process.execPath, "build/index.js"], {
    cwd: new URL("..", import.meta.url).pathname,
    env: { ...process.env, HOST: "127.0.0.1", PORT: String(port) },
    stdout: "ignore",
    stderr: "pipe",
  });

  for (let attempt = 0; attempt < 50; attempt += 1) {
    try {
      const response = await fetch(origin);
      if (response.ok) return;
    } catch {
      await Bun.sleep(40);
    }
  }

  throw new Error("SvelteKit SEO test server did not start in time");
});

afterAll(() => server?.kill());

function request(path: string) {
  return fetch(`${origin}${path}`, {
    headers: { accept: "text/html" },
    redirect: "manual",
  });
}

describe("search discovery contract", () => {
  test("publishes exactly two canonical indexable pages", () => {
    expect(indexableSeoPages.map((page) => page.path)).toEqual(expectedPaths);
    expect(new Set(indexableSeoPages.map((page) => page.title)).size).toBe(2);
    expect(new Set(indexableSeoPages.map((page) => page.description)).size).toBe(2);
    for (const page of indexableSeoPages) {
      expect(page.indexable).toBe(true);
      expect(page.canonicalUrl).toBe(`https://rangelang.org${page.path}`);
      expect(page.canonicalUrl).not.toContain("?");
      expect(page.structuredData).toBeDefined();
    }
  });

  test("SSR-renders complete unique metadata and parseable structured data for every public page", async () => {
    for (const page of indexableSeoPages) {
      const response = await request(page.path);
      const html = await response.text();
      const jsonLd = html.match(
        /<script type="application\/ld\+json">(.*?)<\/script>/,
      )?.[1];

      expect(response.status).toBe(200);
      expect(html).toContain(`<title>${page.title}</title>`);
      expect(html).toContain(`name="description" content="${page.description}"`);
      expect(html).toContain(`rel="canonical" href="${page.canonicalUrl}"`);
      expect(html).toContain(`property="og:url" content="${page.canonicalUrl}"`);
      expect(html).toContain(`property="og:image" content="${page.image}"`);
      expect(html).toContain(`name="twitter:image" content="${page.image}"`);
      expect(jsonLd).toBeDefined();
      expect(() => JSON.parse(jsonLd!)).not.toThrow();
    }
  });

  test("renders homepage search metadata and machine-readable language identity", async () => {
    const response = await request("/");
    const html = await response.text();
    const jsonLd = html.match(
      /<script type="application\/ld\+json">(.*?)<\/script>/,
    )?.[1];

    expect(response.status).toBe(200);
    expect(html).toContain(`<title>${homepageTitle}</title>`);
    expect(html).toContain(`name="description" content="${homepageDescription}"`);
    expect(html).toContain('rel="canonical" href="https://rangelang.org/"');
    expect(html).toContain('property="og:url" content="https://rangelang.org/"');
    expect(html).toContain(repositoryUrl);
    expect(jsonLd).toBeDefined();
    const graph = JSON.parse(jsonLd!);
    expect(graph.map((entry: any) => entry["@type"])).toEqual([
      "WebSite",
      "ComputerLanguage",
    ]);
  });

  // The benchmarks are shelved: their pages answer 404 until they are out again.
  test.skip("canonicalizes benchmark filters and renders unique route metadata", async () => {
    const [indexResponse, detailResponse, articleResponse] = await Promise.all([
      request("/benchmarks?category=constructs"),
      request("/benchmarks/constructs"),
      request("/posts/intro-to-range"),
    ]);
    const [indexHtml, detailHtml, articleHtml] = await Promise.all([
      indexResponse.text(),
      detailResponse.text(),
      articleResponse.text(),
    ]);

    expect(indexResponse.status).toBe(200);
    expect(indexHtml).toContain(
      'rel="canonical" href="https://rangelang.org/benchmarks"',
    );
    expect(indexHtml).not.toContain(
      'rel="canonical" href="https://rangelang.org/benchmarks?category=',
    );
    expect(detailHtml).toContain(
      "<title>Identity construct versus inline pair Benchmark — Range Programming Language</title>",
    );
    expect(detailHtml).toContain('"@type":"Dataset"');
    expect(articleHtml).toContain(
      "<title>Introduction to Range — Range Programming Language</title>",
    );
    expect(articleResponse.status).toBe(200);
    expect(articleResponse.headers.get("x-robots-tag")).toBeNull();
    expect(articleHtml).toContain('"@type":"BlogPosting"');
  });

  test("serves a discoverable robots file and an exact XML sitemap", async () => {
    const [robotsResponse, sitemapResponse] = await Promise.all([
      request("/robots.txt"),
      request("/sitemap.xml"),
    ]);
    const [robots, sitemap] = await Promise.all([
      robotsResponse.text(),
      sitemapResponse.text(),
    ]);
    const locations = [...sitemap.matchAll(/<loc>(.*?)<\/loc>/g)].map(
      (match) => match[1],
    );

    expect(robotsResponse.status).toBe(200);
    expect(robotsResponse.headers.get("content-type")).toContain("text/plain");
    expect(robots).toBe(
      "User-agent: *\nAllow: /\nSitemap: https://rangelang.org/sitemap.xml\n",
    );
    expect(sitemapResponse.status).toBe(200);
    expect(sitemapResponse.headers.get("content-type")).toContain(
      "application/xml",
    );
    expect(locations).toEqual(
      expectedPaths.map((path) => `https://rangelang.org${path}`),
    );
    expect(sitemap).not.toContain("__preview");
    expect(sitemap).not.toContain("?preview=");
  });

  test("blocks experimental routes in production, including preview and data URLs", async () => {
    const draftPaths = allPosts
      .filter((post) => post.draft)
      .map((post) => post.href);
    const hiddenPaths = [...draftPaths, "/design-knots", "/performance", "/api/performance/run", "/__preview/onboarding-sphere", "/__og-card/posts/intro-to-range"];
    for (const path of hiddenPaths.flatMap((path) => [path, `${path}/`, `${path}?preview=range-draft`, `${path}/__data.json`])) {
      let response = await request(path);
      // SvelteKit normalizes trailing slashes before calling the server hook.
      if (path.endsWith("/") && response.status === 308) {
        expect(response.headers.get("location")).toBe(path.slice(0, -1));
        response = await request(response.headers.get("location")!);
      }
      expect(response.status).toBe(404);
      expect(response.headers.get("location")).toBeNull();
      expect(response.headers.get("x-robots-tag")).toBe("noindex, nofollow");
      const html = await response.text();
      expect(html).toBe("Not found");
      expect(html).not.toContain('rel="canonical"');
    }
  });

  test("returns a real noindex error for an unknown route", async () => {
    const response = await request("/this-route-does-not-exist");
    expect(response.status).toBe(404);
    expect(response.headers.get("location")).toBeNull();
    expect(response.headers.get("x-robots-tag")).toBe("noindex, nofollow");
  });

  test("llms.txt lists exactly the same website pages as the sitemap", async () => {
    const response = await request("/llms.txt");
    const body = await response.text();
    expect(response.status).toBe(200);
    expect(response.headers.get("content-type")).toContain("text/plain");
    const links = [...body.matchAll(/\]\((https:\/\/rangelang\.org[^)]*)\)/g)].map((match) => match[1]);
    expect(links).toEqual(expectedPaths.map((path) => `https://rangelang.org${path}`));
    for (const post of allPosts.filter((post) => post.draft)) {
      expect(body).not.toContain(post.href);
    }
  });

  test("the homepage links to the introduction and to nothing that is closed", async () => {
    const html = await (await request("/")).text();
    expect(html).toContain('href="/introduction"');
    const links = [...html.matchAll(/href="((?:\/posts\/|\/features\/|\/benchmarks)[^"]*)"/g)].map((match) => match[1]);
    expect(links).toEqual([]);
  });

  test("the Introduction ends with the full terminal Mandelbrot program and its output", async () => {
    const html = await (await request("/introduction")).text();
    const source = await readFile("../Examples/RangeApp/Samples/Mandelbrot.range", "utf8");
    const ending = html.split('id="download"')[1]!;
    expect(ending).not.toMatch(/commands below|Copy:/);
    const [example, picture] = ending.split('id="mandelbrot-source"')[1]!.split('id="mandelbrot"');
    const text = (raw: string) => raw.replace(/<[^>]+>/g, "").replaceAll("&lt;", "<")
      .replaceAll("&gt;", ">").replaceAll("&quot;", '"').replaceAll("&#39;", "'").replaceAll("&amp;", "&");
    expect(text(example!).replace(/\s/g, "")).toContain(source.replace(/\s/g, ""));
    const printed = await readFile("src/lib/try/Mandelbrot.txt", "utf8");
    expect(text(picture!.split("</pre>")[0]!)).toContain(printed.trimEnd());
  });

  test("both pages tell how to try Range below the GitHub link", async () => {
    const lines = `git clone --depth 1 ${repositoryUrl}\ncd Range\nRange/Compiler/Tools/build-range\n.build/range run Examples/Galaxy`;
    for (const path of expectedPaths) {
      const html = await (await request(path)).text();
      const section = html.split('id="download"')[1]!.split("</section>")[0]!;
      const below = section.split(">GitHub</span>")[1]!;
      expect(below).toContain('aria-label="Try Range from the Terminal"');
      expect(below.match(/<code[^>]*>([^<]*)<\/code>/)?.[1]).toBe(lines);
      expect(below).toContain('aria-label="Copy the four lines"');
      expect(below).toContain("macOS 14 or later · Apple silicon");
    }
  });

  test("the Mac preview is offered only with a downloadable archive", async () => {
    const path = "/downloads/Range-macOS-arm64.zip";
    const html = await (await request("/")).text();
    const archive = Bun.file(`public${path}`);
    const packaged = await archive.exists();
    expect(html.includes(`href="${path}"`)).toBe(packaged);
    if (!packaged) return;
    const introduction = await (await request("/introduction")).text();
    for (const page of [html, introduction]) {
      expect(page.match(/id="download"/g)).toHaveLength(1);
      expect(page).toContain('src="/range-app.png"');
      expect(page).toMatch(/aria-label="Download Range for macOS"[^>]*>\s*<img [^>]*width="14" height="17"/);
      expect(page).toMatch(/<h2[^>]*>Get Range<\/h2>[^]*?range-app\.png[^]*?>GitHub<\/span>[^]*?aria-orientation="vertical"[^]*?aria-label="Download Range for macOS"[^]*?>macOS<\/span>/);
      expect(page.match(/<footer[^>]*>[^]*?<\/footer>/)?.[0]).not.toContain("GitHub");
      expect(page).not.toContain("not notarized by Apple");
      if (page.includes(`href="${path}"`)) {
        const section = page.split('id="download"')[1]!.split("</section>")[0]!;
        expect(section).not.toMatch(/<(details|summary)\b/);
        expect(section).toContain("Developer preview");
        expect(section).toContain("move Range to Applications");
      }
    }
    const response = await request(path);
    expect(response.status).toBe(200);
    expect(await response.arrayBuffer()).toEqual(await archive.arrayBuffer());
  });

  test("everything but the home page and the introduction answers 404", async () => {
    for (const path of closedPaths) {
      const response = await request(path);
      expect(response.status).toBe(404);
    }
    const old = await request("/posts/intro-to-range");
    expect(old.status).toBe(308);
    expect(old.headers.get("location")).toBe("/introduction");
  });

  test("all internal navigation from public pages reaches accessible content", async () => {
    const links = new Set<string>();
    for (const page of indexableSeoPages) {
      const html = await (await request(page.path)).text();
      for (const match of html.matchAll(/<a\b[^>]*\bhref="([^"]+)"/g)) {
        const url = new URL(match[1].replaceAll("&amp;", "&"), `${origin}${page.path}`);
        if (url.origin === origin || url.origin === "https://rangelang.org") {
          links.add(`${url.pathname}${url.search}`);
        }
      }
    }
    expect(links.size).toBeGreaterThan(0);
    for (const link of links) {
      const response = await request(link);
      expect(response.status, link).toBe(200);
      expect(response.headers.get("location"), link).toBeNull();
    }
  });

  test("marks preview, social-card, and utility responses private", async () => {
    for (const path of [
      "/__preview/onboarding-sphere",
      "/__og-card/posts/intro-to-range",
      "/performance",
      "/design-knots",
      "/health",
    ]) {
      const response = await request(path);
      expect(response.headers.get("x-robots-tag")).toBe("noindex, nofollow");
    }
  });

  test("records immutable full-source snapshots with verified hashes", async () => {
    const snapshotRoot = resolve(
      new URL("../src/lib/content/source-snapshots", import.meta.url).pathname,
    );
    const manifest = JSON.parse(
      await readFile(resolve(snapshotRoot, "manifest.json"), "utf8"),
    );
    expect(manifest.sourceCommit).toMatch(/^[0-9a-f]{40}$/);
    expect(manifest.files).toHaveLength(5);
    for (const file of manifest.files) {
      const content = await readFile(resolve(snapshotRoot, file.snapshot));
      expect(createHash("sha256").update(content).digest("hex")).toBe(
        file.sha256,
      );
    }
  });
});
