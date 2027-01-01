// The service that receives the reports of Prisma HOME (Cloudflare Workers) and
// leaves each one in a PRIVATE repository: the ZIP as a file and an issue whose
// number is the report's. The key of GitHub is only here, never in the console.
//   REPO          variable, "owner/repository"
//   GITHUB_TOKEN  secret: fine-grained, only that repository, Contents and Issues: read and write
// Nothing else to set up. Tested by tools/report_server/test.mjs (node).
const MAX = 6 * 1024 * 1024; // of a ZIP
const PER_HOUR = 5;          // from one address, while this copy of the service lives
const PER_DAY = 80;          // in all: counted in GitHub

const recent = new Map();
let isPrivate = false;       // asked once; only a yes is remembered

const answer = (status, body) => new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json; charset=utf-8", "cache-control": "no-store" } });

function github(env, path, init = {}) {
  return fetch("https://api.github.com/repos/" + env.REPO + path, {
    ...init,
    headers: { authorization: "Bearer " + env.GITHUB_TOKEN, accept: "application/vnd.github+json", "x-github-api-version": "2022-11-28", "user-agent": "prisma-home-reportes", "content-type": "application/json" },
  });
}

// What is missing, or null. A public repository never receives a report.
async function problem(env) {
  if (!/^[\w.-]+\/[\w.-]+$/.test(env.REPO || "")) return "falta la variable REPO (usuario/repositorio)";
  if (!env.GITHUB_TOKEN) return "falta el secreto GITHUB_TOKEN";
  if (isPrivate) return null;
  const r = await github(env, "");
  if (r.status === 401) return "GitHub no acepta la clave: puede haber vencido";
  if (!r.ok) return "la clave no puede abrir ese repositorio (GitHub respondió " + r.status + ")";
  if ((await r.json()).private !== true) return "el repositorio no es privado";
  isPrivate = true;
  return null;
}

function tooMany(address, now) {
  for (const [a, times] of recent) if (now - times[times.length - 1] > 3600e3) recent.delete(a);
  const times = (recent.get(address) || []).filter((t) => now - t < 3600e3);
  if (times.length >= PER_HOUR) return true;
  recent.set(address, [...times, now]);
  return false;
}

// RESUMEN.txt out of the ZIP; null when it is not a report of Prisma HOME.
async function summaryOf(zip) {
  const v = new DataView(zip.buffer, zip.byteOffset, zip.byteLength);
  if (zip.length < 22 || v.getUint32(0, true) !== 0x04034b50) return null;
  let end = zip.length - 22;
  while (end >= 0 && end > zip.length - 70000 && v.getUint32(end, true) !== 0x06054b50) --end;
  if (end < 0 || v.getUint32(end, true) !== 0x06054b50) return null;
  let at = v.getUint32(end + 16, true);
  for (let n = v.getUint16(end + 10, true); n > 0 && at + 46 <= zip.length && v.getUint32(at, true) === 0x02014b50; --n) {
    const method = v.getUint16(at + 10, true), packed = v.getUint32(at + 20, true), names = v.getUint16(at + 28, true), from = v.getUint32(at + 42, true);
    const name = new TextDecoder().decode(zip.subarray(at + 46, at + 46 + names));
    at += 46 + names + v.getUint16(at + 30, true) + v.getUint16(at + 32, true);
    if (name !== "RESUMEN.txt" && name !== "SUMMARY.txt") continue;
    if (from + 30 > zip.length || packed > 65536) return null;
    const start = from + 30 + v.getUint16(from + 26, true) + v.getUint16(from + 28, true);
    const body = zip.subarray(start, start + packed);
    if (method === 0) return new TextDecoder().decode(body).slice(0, 20000);
    if (method !== 8) return null;
    // Read only as far as needed: a small piece can unpack into a huge one.
    const reader = new Blob([body]).stream().pipeThrough(new DecompressionStream("deflate-raw")).getReader();
    const text = new TextDecoder();
    let out = "";
    while (out.length < 20000) {
      const { done, value } = await reader.read();
      if (done) break;
      out += text.decode(value, { stream: true });
    }
    await reader.cancel().catch(() => {});
    return out.slice(0, 20000);
  }
  return null;
}

// Text written by somebody else: it names nobody and closes no block.
const plain = (s) => s.replace(/\r/g, "").replace(/[\u0000-\u0009\u000b-\u001f]/g, " ").replace(/@/g, "@\u200b").replace(/~~~/g, "~ ~ ~");

function base64(bytes) {
  if (bytes.toBase64) return bytes.toBase64();
  let s = "";
  for (let i = 0; i < bytes.length; i += 0x8000) s += String.fromCharCode.apply(null, bytes.subarray(i, i + 0x8000));
  return btoa(s);
}

async function receive(request, env) {
  if (Number(request.headers.get("content-length") || 0) > MAX) return answer(413, { error: "size" });
  const now = Date.now();
  if (tooMany(request.headers.get("cf-connecting-ip") || "", now)) return answer(429, { error: "often" });
  const zip = new Uint8Array(await request.arrayBuffer());
  if (zip.length > MAX) return answer(413, { error: "size" });
  const summary = await summaryOf(zip).catch(() => null);
  if (!summary || !/^(REPORTE DE PRISMA HOME|PRISMA HOME REPORT)\n/.test(summary)) return answer(400, { error: "report" });
  const why = await problem(env);
  if (why) { console.error(why); return answer(503, { error: "setup" }); }

  const day = new Date(now - 86400e3).toISOString();
  const last = await github(env, "/issues?state=all&sort=created&direction=desc&per_page=" + PER_DAY + "&since=" + day);
  if (!last.ok) return answer(502, { error: "github" });
  if ((await last.json()).filter((i) => i.created_at > day).length >= PER_DAY) return answer(429, { error: "full" });

  const version = (summary.match(/^Prisma HOME: ([\w.]{1,20})/m) || [])[1] || "?";
  let note = "";
  try { note = decodeURIComponent(request.headers.get("x-prisma-note") || "").slice(0, 400).trim(); } catch {}
  const found = summary.split("\n").filter((l) => l.startsWith("- ")).map((l) => l.slice(2));
  const stamp = new Date(now).toISOString();
  const path = "reportes/" + stamp.slice(0, 7) + "/" + stamp.slice(0, 19).replace(/[T:]/g, "-") + "-" + crypto.randomUUID().slice(0, 8) + ".zip";

  // Two at once: GitHub refuses one of them (409), and it goes again.
  const file = '{"message":"Reporte recibido","content":"' + base64(zip) + '"}';
  let put;
  for (let i = 0; i < 3; ++i) {
    put = await github(env, "/contents/" + path, { method: "PUT", body: file });
    if (put.status !== 409) break;
  }
  if (!put.ok) { console.error("file", put.status); return answer(502, { error: "github" }); }
  const first = plain(note || found[0] || "Sin problemas conocidos").replace(/\n/g, " ").slice(0, 120);
  const issue = await github(env, "/issues", { method: "POST", body: JSON.stringify({
    title: "[" + version + "] " + first + (!note && found.length > 1 ? " +" + (found.length - 1) : ""),
    body: (note ? "**Qué pasó, según la persona:**\n\n~~~text\n" + plain(note) + "\n~~~\n\n" : "") +
      "[Descargar el reporte completo](https://github.com/" + env.REPO + "/blob/HEAD/" + path + ")\n\n~~~text\n" + plain(summary) + "\n~~~\n",
    labels: version === "?" ? [] : [version] }) });
  if (!issue.ok) { console.error("issue", issue.status); return answer(502, { error: "github" }); }
  return answer(201, { number: (await issue.json()).number });
}

export default {
  async fetch(request, env) {
    try {
      const { pathname } = new URL(request.url);
      if (pathname === "/reporte" && request.method === "POST") return await receive(request, env);
      if (pathname === "/" && request.method === "GET") {
        const why = await problem(env);
        return new Response(why ? "Falta algo: " + why + "." : "Listo: los reportes de Prisma HOME llegan a un repositorio privado.", { headers: { "content-type": "text/plain; charset=utf-8", "cache-control": "no-store" } });
      }
      return answer(404, { error: "path" });
    } catch (e) {
      console.error(String(e));
      return answer(500, { error: "service" });
    }
  },
};
