// A stand-in for GitHub, and the service on a port of this PC:
//   node tools/update_server/fake.mjs <port>
import http from "node:http";
import { createHash } from "node:crypto";
import worker from "./worker.js";
export const ZIP = Buffer.alloc(300000, "prisma");
export const digest = "sha256:" + createHash("sha256").update(ZIP).digest("hex");
export const state = { build: 301, token: "K", down: false, none: false };
const release = (n) => ({ tag_name: "b" + n, name: "Prisma HOME 5.8", published_at: "2027-01-01T00:00:00Z", body: "Nuevo:\n- Algo", draft: false, prerelease: false, author: { login: "secret" },
  assets: [{ id: 7, name: "symbols.zip", size: 1, digest }, { id: 42, name: "OmniLaunch.zip", size: ZIP.length, digest }] });
globalThis.fetch = async (url, init = {}) => {
  const key = new Headers(init.headers).get("authorization"), json = (s, b) => new Response(JSON.stringify(b), { status: s });
  if (url === "https://files.example/x") return key ? json(400, { error: "the key went out" }) : new Response(ZIP, { headers: { "content-length": String(ZIP.length) } });
  const base = "https://api.github.com/repos/o/priv";
  if (!url.startsWith(base)) throw new Error("unexpected " + url);
  if (state.down) return json(500, {});
  if (key !== "Bearer " + state.token) return json(401, {});
  const p = url.slice(base.length);
  if (p === "") return json(200, { private: true });
  if (p === "/releases/latest") return state.none ? json(404, {}) : json(200, release(state.build));
  if (p === "/releases?per_page=6") return json(200, [release(state.build), { ...release(state.build + 1), draft: true }]);
  if (p === "/releases/assets/42" && init.redirect === "manual") return new Response(null, { status: 302, headers: { location: "https://files.example/x" } });
  return json(404, {});
};
export const env = { REPO: "o/priv", GITHUB_TOKEN: "K", ACCESS_CODE: "Mi-Casa 2027 Azul" };
if (process.argv[1]?.endsWith("fake.mjs"))
  http.createServer(async (q, s) => {
    if (q.url === "/test-down") { state.down = true; return s.end(); }
    if (q.url === "/test-up") { state.down = false; return s.end(); }
    const r = await worker.fetch(new Request("http://" + q.headers.host + q.url, { method: q.method, headers: q.headers }), env);
    s.writeHead(r.status, Object.fromEntries(r.headers));
    s.end(Buffer.from(await r.arrayBuffer()));
  }).listen(Number(process.argv[2]), "127.0.0.1", () => console.log("ready"));
