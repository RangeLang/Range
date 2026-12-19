// Optional local preview: node scripts/preview-phrase.mjs /path/to/NestedRuns
// Only the three validated MIDI notes go to the native example.
import { execFile } from "node:child_process";
import { resolve } from "node:path";
import { createServer } from "vite";

if (!process.argv[2]) throw new Error("Pass the path to the NestedRuns executable");
const executable = resolve(process.argv[2]);
const host = "127.0.0.1";
const port = 4180;
const server = await createServer({
  server: { host, port, strictPort: true },
  plugins: [{
    name: "local-phrase",
    configureServer(vite) {
      vite.middlewares.use("/phrase", async (req, res) => {
        if (req.method !== "POST" || req.headers.host !== `${host}:${port}` ||
            req.headers.origin !== `http://${host}:${port}` || req.headers["content-type"] !== "application/json") {
          return res.writeHead(403).end();
        }
        try {
          let body = "";
          for await (const chunk of req) {
            body += chunk;
            if (body.length > 96) return res.writeHead(413).end();
          }
          const notes = JSON.parse(body);
          if (!Array.isArray(notes) || notes.length !== 3 ||
              !notes.every(n => Number.isInteger(n) && n >= 0 && n <= 127)) {
            return res.writeHead(400).end();
          }
          execFile(executable, ["--phrase", JSON.stringify(notes), "--json"], { timeout: 3000, maxBuffer: 256 }, (error, out) => {
            if (error) return res.writeHead(503).end();
            res.writeHead(200, { "Content-Type": "application/json" }).end(out);
          });
        } catch {
          res.writeHead(400).end();
        }
      });
    },
  }],
});
await server.listen();
server.printUrls();
