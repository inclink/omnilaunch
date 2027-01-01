// The service the consoles ask for new versions of Prisma HOME (Cloudflare
// Workers). The releases are in a PRIVATE repository; the key of GitHub is only
// here, and a console shows an access code instead.
//   REPO          variable, "owner/repository"
//   GITHUB_TOKEN  secret: fine-grained, only that repository, Contents: read-only
//   ACCESS_CODE   secret: 12 letters or numbers at least; spaces and dashes do not count
// It gives nothing but the releases and their OmniLaunch.zip: never the code.
// Nothing else to set up. Tested by tools/update_server/test.mjs (node).
const ASSET = "OmniLaunch.zip";     // kAsset in the console
const LINK_DAYS = 7;                // how long a download link works
const WRONG_PER_HOUR = 20;          // from one address, while this copy of the service lives

const wrong = new Map();

const answer = (status, body) => new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" } });
const clean = (s) => (s || "").replace(/[^A-Za-z0-9]/g, "").toLowerCase(); // as cleanCode in core/UpdateSource
const bytes = (s) => new TextEncoder().encode(s);

function github(env, path, init = {}) {
  return fetch("https://api.github.com/repos/" + env.REPO + path, {
    ...init,
    headers: { authorization: "Bearer " + env.GITHUB_TOKEN, accept: "application/vnd.github+json", "x-github-api-version": "2022-11-28", "user-agent": "prisma-home-updates", ...init.headers },
  });
}

async function sign(env, text) {
  const key = await crypto.subtle.importKey("raw", bytes(clean(env.ACCESS_CODE)), { name: "HMAC", hash: "SHA-256" }, false, ["sign"]);
  return [...new Uint8Array(await crypto.subtle.sign("HMAC", key, bytes(text)))].map((b) => b.toString(16).padStart(2, "0")).join("");
}

// Compared by their signatures: the time it takes says nothing about the code.
async function same(env, a, b) {
  const [x, y] = await Promise.all([sign(env, "=" + a), sign(env, "=" + b)]);
  let d = 0;
  for (let i = 0; i < x.length; ++i) d |= x.charCodeAt(i) ^ y.charCodeAt(i);
  return d === 0;
}

const missing = (env) =>
  !/^[\w.-]+\/[\w.-]+$/.test(env.REPO || "") ? "falta la variable REPO (usuario/repositorio)"
  : !env.GITHUB_TOKEN ? "falta el secreto GITHUB_TOKEN"
  : !env.ACCESS_CODE ? "falta el secreto ACCESS_CODE"
  : clean(env.ACCESS_CODE).length < 12 ? "ACCESS_CODE debe tener 12 letras o números como mínimo"
  : null;

// What is missing, or null.
async function problem(env) {
  const m = missing(env);
  if (m) return m;
  const r = await github(env, "");
  if (r.status === 401) return "GitHub no acepta la clave: puede haber vencido";
  if (!r.ok) return "la clave no puede abrir ese repositorio (GitHub respondió " + r.status + ")";
  const l = await github(env, "/releases/latest");
  if (l.status === 404) return "todavía no hay ninguna versión publicada en ese repositorio";
  if (!l.ok) return "la clave no puede leer las versiones: necesita el permiso Contents (GitHub respondió " + l.status + ")";
  return null;
}

function guesses(address, now) {
  for (const [a, times] of wrong) if (now - times[times.length - 1] > 3600e3) wrong.delete(a);
  return (wrong.get(address) || []).filter((t) => now - t < 3600e3);
}

// A release as the console reads it: the same names as GitHub's, and only those.
async function shown(r, env, origin) {
  const assets = [];
  for (const a of r.assets || []) {
    if (a.name !== ASSET) continue;
    const until = Math.floor(Date.now() / 1000) + LINK_DAYS * 86400;
    assets.push({ name: a.name, size: a.size, digest: a.digest || "", browser_download_url: origin + "/zip/" + a.id + "/" + until + "/" + (await sign(env, a.id + "/" + until)) });
  }
  return { tag_name: r.tag_name, name: r.name, published_at: r.published_at, body: r.body, assets };
}

async function zip(env, id, until, signature) {
  if (Number(until) < Date.now() / 1000 || !(await same(env, signature, await sign(env, id + "/" + until)))) return answer(403, { error: "link" });
  // GitHub sends to its store of files: there without the key.
  let r = await github(env, "/releases/assets/" + id, { headers: { accept: "application/octet-stream" }, redirect: "manual" });
  if (r.status >= 300 && r.status < 400) r = await fetch(r.headers.get("location"), { headers: { "user-agent": "prisma-home-updates" } });
  if (!r.ok) { console.error("zip", r.status); return answer(502, { error: "github" }); }
  const headers = { "content-type": "application/zip", "cache-control": "no-store" };
  const size = r.headers.get("content-length");
  if (size) headers["content-length"] = size;
  return new Response(r.body, { headers });
}

export default {
  async fetch(request, env) {
    try {
      const { pathname, origin } = new URL(request.url);
      if (request.method !== "GET") return answer(405, { error: "method" });
      if (pathname === "/") {
        const why = await problem(env);
        return new Response(why ? "Falta algo: " + why + "." : "Listo: las consolas con el código de acceso reciben las versiones de Prisma HOME.", { headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" } });
      }
      const why = missing(env);
      if (why) { console.error(why); return answer(503, { error: "setup" }); }
      const link = pathname.match(/^\/zip\/(\d{1,15})\/(\d{1,12})\/([0-9a-f]{64})$/);
      if (link) return await zip(env, link[1], link[2], link[3]);
      if (pathname !== "/latest" && pathname !== "/releases") return answer(404, { error: "path" });

      const address = request.headers.get("cf-connecting-ip") || "", now = Date.now(), before = guesses(address, now);
      if (before.length >= WRONG_PER_HOUR) return answer(429, { error: "often" });
      if (!(await same(env, clean(request.headers.get("x-prisma-code")), clean(env.ACCESS_CODE)))) {
        wrong.set(address, [...before, now]);
        return answer(401, { error: "code" });
      }
      const r = await github(env, pathname === "/latest" ? "/releases/latest" : "/releases?per_page=6");
      if (!r.ok) { console.error("releases", r.status); return answer(502, { error: "github" }); }
      const got = await r.json();
      if (!Array.isArray(got)) return answer(200, await shown(got, env, origin));
      return answer(200, await Promise.all(got.filter((x) => !x.draft && !x.prerelease).map((x) => shown(x, env, origin))));
    } catch (e) {
      console.error(String(e));
      return answer(500, { error: "service" });
    }
  },
};
