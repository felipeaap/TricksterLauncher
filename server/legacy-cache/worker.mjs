// Cloudflare Worker ES module. Route only the three legacy paths in wrangler.toml.
const HOST = "l.tricksterclassic.com";
const PATCH = "/patch/";

// Only decoded, immutable data can be reused across requests in one isolate.
// Never share a pending fetch or retain a Response from a different request.
let snapshot;

function clientResponse(response, status) {
  const headers = new Headers(response.headers);
  // The public URL never changes. Keep the origin's immutable policy inside the CDN.
  headers.delete("expires");
  headers.set("cache-control", "no-store");
  headers.set("x-legacy-cache", status);
  return new Response(response.body, {
    status: response.status,
    statusText: response.statusText,
    headers,
  });
}

function downloadRequest(url, request) {
  const headers = new Headers(request.headers);
  // An ETag based on size and timestamp can repeat during a fast replacement.
  headers.delete("if-modified-since");
  headers.delete("if-none-match");
  return new Request(url, { method: request.method, headers, redirect: "manual" });
}

async function direct(request, status) {
  const response = await fetch(downloadRequest(request.url, request), { cache: "no-store" });
  return clientResponse(response, status);
}

async function readIndex(url) {
  const response = await fetch(url, {
    cache: "no-store", redirect: "manual", signal: AbortSignal.timeout(5000),
  });
  if (response.status !== 200) {
    await response.body?.cancel();
    throw new Error("Unavailable index");
  }
  return response;
}

async function currentMap(origin) {
  // version.bin is the commit point shared with the old launcher. Read it for
  // every request so two different edges see the same release, even on rollback.
  const current = await readIndex(origin + "/version.bin");
  const version = (await current.text()).trim();
  if (!/^[1-9][0-9]{0,9}$/.test(version)) throw new Error("Bad version");
  if (snapshot?.version === version) return snapshot;

  const response = await readIndex(origin + "/legacy-cache/v" + version + ".json");
  const data = await response.json();
  if (data?.version !== version || !data.files || typeof data.files !== "object" ||
      Array.isArray(data.files)) throw new Error("Bad map");
  snapshot = data;
  return data;
}

export default {
  async fetch(request) {
    const url = new URL(request.url);
    if (url.hostname !== HOST || !["GET", "HEAD"].includes(request.method))
      return fetch(request);
    if (url.pathname === "/version.bin" || url.pathname === "/files.xml")
      return direct(request, "index");
    if (!url.pathname.startsWith(PATCH) || /\.php$/i.test(url.pathname))
      return fetch(request);

    let key;
    try {
      key = decodeURIComponent(url.pathname.slice(PATCH.length)).toLowerCase();
    } catch {
      return direct(request, "invalid-path");
    }
    if (key.split("/").some(part => !part || part === "." || part === "..") ||
        /[\\\x00-\x1f]/.test(key)) return direct(request, "invalid-path");

    let map;
    try {
      map = await currentMap(url.origin);
    } catch {
      // A manual patch can go live before its map. Never reuse the old hash.
      return direct(request, "no-map");
    }
    const hash = Object.hasOwn(map.files, key) && map.files[key];
    if (typeof hash !== "string" || !/^[0-9a-f]{32}$/.test(hash))
      return direct(request, "unmapped");

    // Derive the entire cache key on the server. Ignore any client-supplied h.
    url.search = "?h=" + hash;
    const response = await fetch(downloadRequest(url, request));
    return clientResponse(response, "v" + map.version + "; h=" + hash);
  },
};
