// node tools/update_server/test.mjs
import assert from "node:assert/strict";
import { ZIP, digest, state, env } from "./fake.mjs";
import worker from "./worker.js";
console.error = () => {};
const ask = (path, code, ip = "1", e = env, method = "GET") => worker.fetch(new Request("https://u.example" + path, { method, headers: { "cf-connecting-ip": ip, ...(code === undefined ? {} : { "x-prisma-code": code }) } }), e);
const home = async (e) => (await ask("/", undefined, "1", e)).text();

assert.match(await home(env), /^Listo/);
assert.match(await home({ ...env, REPO: "" }), /REPO/);
assert.match(await home({ ...env, GITHUB_TOKEN: "" }), /GITHUB_TOKEN/);
assert.match(await home({ ...env, ACCESS_CODE: undefined }), /falta el secreto ACCESS_CODE/);
assert.match(await home({ ...env, ACCESS_CODE: "corto - 123" }), /12 letras/);
assert.match(await home({ ...env, GITHUB_TOKEN: "old" }), /vencido/);
state.none = true; assert.match(await home(env), /ninguna versión/); state.none = false;
assert.equal((await ask("/latest", "micasa2027azul", "1", { ...env, ACCESS_CODE: "" })).status, 503);

for (const code of [undefined, "", "micasa2027azu", "micasa2027azull"]) assert.equal((await ask("/latest", code, "2")).status, 401);
const r = await ask("/latest", "MICASA 2027-azul");
assert.equal(r.status, 200);
const latest = await r.json(), text = JSON.stringify(latest);
assert.equal(latest.tag_name, "b301");
assert.equal(latest.assets.length, 1);
assert.equal(latest.assets[0].digest, digest);
assert(!/secret|api\.github|micasa|Azul/i.test(text));
const list = await (await ask("/releases", "micasa2027azul")).json();
assert.deepEqual(list.map((x) => x.tag_name), ["b301"]); // no draft

const url = new URL(latest.assets[0].browser_download_url).pathname;
const file = await ask(url); // the link is enough: a download carries no code
assert.equal(file.status, 200);
assert.equal(file.headers.get("content-length"), String(ZIP.length));
assert(Buffer.from(await file.arrayBuffer()).equals(ZIP));
const [, , id, until, sig] = url.split("/");
assert.equal((await ask(`/zip/7/${until}/${sig}`)).status, 403);
assert.equal((await ask(`/zip/${id}/${Number(until) + 1}/${sig}`)).status, 403);
assert.equal((await ask(url, undefined, "1", { ...env, ACCESS_CODE: "otro codigo nuevo" })).status, 403);
const real = Date.now; Date.now = () => real() + 8 * 86400e3; assert.equal((await ask(url)).status, 403); Date.now = real;

for (const p of ["/contents/x", "/zip/42", "/latest/", "/releases/latest"]) assert.equal((await ask(p, "micasa2027azul")).status, 404);
assert.equal((await ask("/latest", "micasa2027azul", "1", env, "POST")).status, 405);
for (let i = 0; i < 20; ++i) assert.equal((await ask("/latest", "x" + i, "3")).status, 401);
assert.equal((await ask("/latest", "micasa2027azul", "3")).status, 429);
assert.equal((await ask("/latest", "micasa2027azul", "4")).status, 200);
state.down = true; assert.equal((await ask("/latest", "micasa2027azul")).status, 502); state.down = false;
console.log("update service: ok");
