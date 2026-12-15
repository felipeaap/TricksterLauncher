// Run with node --test worker.test.cjs and miniflare installed in an isolated directory.
const { test } = require("node:test");
const assert = require("node:assert/strict");
const path = require("node:path");
const { Miniflare, Response, convertV4MiniflareOptions } = require("miniflare");

const host = "https://l.tricksterclassic.com";
const dll = "/patch/TrickLibClient.dll";
const first = "a".repeat(32);
const second = "b".repeat(32);
const other = "c".repeat(32);

async function runtime(t) {
  const state = { version: "28", log: [], missing: false };
  const mf = new Miniflare(convertV4MiniflareOptions({
    name: "legacy-cache",
    modules: true,
    scriptPath: path.join(__dirname, "worker.mjs"),
    compatibilityDate: "2026-09-01",
    outboundService(req) {
      const url = new URL(req.url);
      state.log.push({ url: url.pathname + url.search, method: req.method, headers: req.headers });
      if (url.pathname === "/version.bin")
        return new Response(state.version + "\r\n");
      if (url.pathname.startsWith("/legacy-cache/")) {
        if (state.missing) return new Response("missing", { status: 404 });
        return Response.json({
          version: state.invalid ? "27" : state.version,
          files: {
            "tricklibclient.dll": state.version === "28" ? first : second,
            "data/my file.nri": other,
          },
        });
      }
      const range = req.headers.get("range");
      return new Response(req.method === "HEAD" ? null : range ? "bc" : "abc", {
        status: range ? 206 : 200,
        headers: {
          "cache-control": "public, max-age=604800, immutable",
          expires: "Sun, 13 Dec 2037 02:00:00 GMT",
          ...(range ? { "content-range": "bytes 1-2/3" } : {}),
        },
      });
    },
  }));
  t.after(() => mf.dispose());
  state.get = async (route, init) => {
    const response = await mf.dispatchFetch(host + route, init);
    return { status: response.status, headers: response.headers, body: await response.text() };
  };
  return state;
}

test("only changed paths switch keys, including rollback and forged query strings", async t => {
  const s = await runtime(t);
  for (const [version, hash] of [["28", first], ["29", second], ["28", first]]) {
    s.version = version;
    const res = await s.get(dll + "?h=forged&v=0");
    assert.equal(res.headers.get("x-legacy-cache"), "v" + version + "; h=" + hash);
    assert.equal(res.headers.get("cache-control"), "no-store");
    assert.equal(res.headers.get("expires"), null);
    assert.equal(s.log.at(-1).url, dll + "?h=" + hash);
    assert.equal(res.body, "abc");
    await s.get("/patch/Data/My%20File.nri");
    assert.equal(s.log.at(-1).url, "/patch/Data/My%20File.nri?h=" + other);
  }
  assert.equal(s.log.filter(e => e.url.startsWith("/legacy-cache/")).length, 3);
  assert.equal(s.log.filter(e => e.url === "/version.bin").length, 6);
});

test("range, HEAD, conditional requests and metadata", async t => {
  const s = await runtime(t);
  const part = await s.get(dll, { headers: { range: "bytes=1-2", "if-none-match": "old" } });
  assert.equal(part.status, 206);
  assert.equal(part.headers.get("content-range"), "bytes 1-2/3");
  assert.equal(part.body, "bc");
  assert.equal(s.log.at(-1).headers.get("if-none-match"), null);
  assert.equal(s.log[0].headers.get("range"), null);
  assert.equal((await s.get(dll, { method: "HEAD" })).body, "");
  assert.equal(s.log.at(-1).method, "HEAD");
  for (const url of ["/version.bin?ts=1", "/files.xml"]) {
    const index = await s.get(url);
    assert.equal(index.headers.get("x-legacy-cache"), "index");
    assert.equal(index.headers.get("cache-control"), "no-store");
    assert.match(s.log.at(-1).headers.get("cache-control") || "", /no-cache/);
  }
});

test("missing, mismatched or delayed map never uses previous key", async t => {
  const s = await runtime(t);
  await s.get(dll);
  s.version = "29";
  for (const flag of ["missing", "invalid"]) {
    s[flag] = true;
    const fail = await s.get(dll);
    assert.equal(fail.headers.get("x-legacy-cache"), "no-map");
    assert.equal(s.log.at(-1).url, dll);
    assert.match(s.log.at(-1).headers.get("cache-control") || "", /no-cache/);
    s[flag] = false;
  }
  await s.get(dll);
  assert.equal(s.log.at(-1).url, dll + "?h=" + second);
  const unknown = await s.get("/patch/older.nri");
  assert.equal(unknown.headers.get("x-legacy-cache"), "unmapped");
  assert.equal(s.log.at(-1).url, "/patch/older.nri");
});

test("v2, non-metadata, PHP and POST pass through unmodified", async t => {
  const s = await runtime(t);
  for (const route of ["/v2/foo?h=1", "/version.bin.bak", "/patch/auth.php?original", "/files.xml2"]) {
    const res = await s.get(route);
    assert.equal(res.headers.get("x-legacy-cache"), null);
    assert.equal(s.log.at(-1).url, route);
  }
  await s.get(dll, { method: "POST" });
  assert.equal(s.log.at(-1).method, "POST");
  assert.equal(s.log.length, 5);
});
