// node tools/report_server/test.mjs <a real report .zip made by tools/report_test>
import assert from "node:assert";
import { readFileSync } from "node:fs";
import zlib from "node:zlib";
const zip = readFileSync(process.argv[2]);
const files = {}, issues = []; let priv = true, conflict = 0, auth = 200, old = [];
globalThis.fetch = async (url, init = {}) => {
  const json = (s, b) => new Response(JSON.stringify(b), { status: s });
  assert.equal(init.headers.authorization, "Bearer K"); assert(url.startsWith("https://api.github.com/repos/o/priv"));
  const p = url.slice("https://api.github.com/repos/o/priv".length);
  if (auth !== 200) return json(auth, {});
  if (p === "") return json(200, { private: priv });
  if (p.startsWith("/issues?")) return json(200, old);
  if (p.startsWith("/contents/")) { if (conflict-- > 0) return json(409, {}); files[p.slice(10)] = Buffer.from(JSON.parse(init.body).content, "base64"); return json(201, {}); }
  if (p === "/issues") { issues.push(JSON.parse(init.body)); return json(201, { number: issues.length + 41 }); }
  assert(0, p);
};
const errors = []; console.error = (e) => errors.push(e);
let copy = 0; const fresh = async () => (await import("./worker.js?" + ++copy)).default;
const env = { REPO: "o/priv", GITHUB_TOKEN: "K" };
const send = (w, body, h = {}, e = env) => w.fetch(new Request("https://x.dev/reporte", { method: "POST", body, headers: { "cf-connecting-ip": "1.1.1.1", ...h } }), e);
const home = async (w, e = env) => (await w.fetch(new Request("https://x.dev/"), e)).text();
let w = await fresh();
assert.match(await home(w), /^Listo/); assert.match(await home(w, {}), /REPO/); assert.match(await home(w, { REPO: "o/priv" }), /GITHUB_TOKEN/);
let r = await send(w, zip, { "x-prisma-note": encodeURIComponent("Se cerró al abrir @alguien\n~~~\n# hola") }); assert.equal(r.status, 201); assert.deepEqual(await r.json(), { number: 42 });
assert(Object.values(files)[0].equals(zip)); assert.match(Object.keys(files)[0], /^reportes\/\d{4}-\d\d\/[\d-]+-[0-9a-f]{8}\.zip$/);
assert(!/@[a-z]/.test(issues[0].body + issues[0].title)); assert.equal(issues[0].body.match(/^~~~/gm).length, 4); assert.match(issues[0].body, /REPORTE DE PRISMA HOME/);
conflict = 2; r = await send(w, zip); assert.equal(r.status, 201); console.log(issues[1].title); console.log(issues[1].labels);
for (let i = 0; i < 3; ++i) assert.equal((await send(w, zip)).status, 201); assert.equal((await send(w, zip)).status, 429); // one address
assert.equal((await send(w, zip, { "cf-connecting-ip": "2.2.2.2" })).status, 201);
const n = Object.keys(files).length; w = await fresh();
assert.equal((await send(w, Buffer.from("hola"))).status, 400); assert.equal((await send(w, zip.subarray(0, zip.length - 300))).status, 400); assert.equal((await send(w, Buffer.alloc(6291457))).status, 413);
const junk = Buffer.from(zip); junk.fill(0xff, zip.length - 60, zip.length - 22); assert([400, 201].includes((await send(w, junk)).status));
w = await fresh(); priv = false; assert.equal((await send(w, zip)).status, 503); assert.match(await home(w), /no es privado/); priv = true; // never in a public one
auth = 401; w = await fresh(); assert.match(await home(w), /vencido/); assert.equal((await send(w, zip)).status, 503); auth = 200;
old = Array(80).fill({ created_at: new Date().toISOString() }); w = await fresh(); assert.equal((await send(w, zip)).status, 429); old = [];
assert.equal((await w.fetch(new Request("https://x.dev/otra"), env)).status, 404);
assert(!JSON.stringify(errors).includes("Bearer")); const t = process.cpuUsage(); w = await fresh(); await send(w, zip); console.log("cpu ms", process.cpuUsage(t).user / 1000, "zip", zip.length);
console.log("SERVICE OK");
