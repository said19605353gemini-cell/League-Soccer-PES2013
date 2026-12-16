/*! coi-serviceworker - COOP/COEP headers for Emscripten pthreads on static hosts (GitHub Pages) */
if (typeof window === "undefined") {
  self.addEventListener("install", () => self.skipWaiting());
  self.addEventListener("activate", (event) => event.waitUntil(self.clients.claim()));

  self.addEventListener("fetch", (event) => {
    const req = event.request;
    try {
      if (new URL(req.url).origin !== self.location.origin) {
        return;
      }
    } catch (_) {}
    if (req.cache === "only-if-cached" && req.mode !== "same-origin") {
      return;
    }

    event.respondWith(
      fetch(req)
        .then((response) => {
          if (response.status === 0) {
            return response;
          }
          const headers = new Headers(response.headers);
          headers.set("Cross-Origin-Embedder-Policy", "credentialless");
          headers.set("Cross-Origin-Opener-Policy", "same-origin");
          headers.set("Cross-Origin-Resource-Policy", "cross-origin");
          return new Response(response.body, {
            status: response.status,
            statusText: response.statusText,
            headers,
          });
        })
        .catch((err) => {
          console.error("[coi-sw] fetch failed:", err);
          return Response.error();
        })
    );
  });
} else {
  (async function registerCoi() {
    if (window.crossOriginIsolated) {
      try { sessionStorage.removeItem("gf_coi_reloaded_ts"); } catch (_) {}
      window.__GF_COI_READY = Promise.resolve(true);
      return;
    }
    if (!("serviceWorker" in navigator)) {
      window.__GF_COI_READY = Promise.resolve(false);
      return;
    }

    window.__GF_COI_READY = new Promise(async (resolve) => {
      try {
        const reg = await navigator.serviceWorker.register("./coi-serviceworker.js", {
          scope: "./",
        });

        const tryReloadOnce = () => {
          if (window.crossOriginIsolated) return false;
          const now = Date.now();
          let lastTs = 0;
          try {
            lastTs = parseInt(sessionStorage.getItem("gf_coi_reloaded_ts") || "0", 10) || 0;
          } catch (_) {}
          if (now - lastTs > 10000) {
            try { sessionStorage.setItem("gf_coi_reloaded_ts", String(now)); } catch (_) {}
            window.location.replace(window.location.href);
            return true;
          }
          return false;
        };

        if (reg.active && navigator.serviceWorker.controller) {
          if (tryReloadOnce()) return;
          resolve(window.crossOriginIsolated);
          return;
        }

        const sw = reg.installing || reg.waiting || reg.active;
        if (sw) {
          sw.addEventListener("statechange", () => {
            if (sw.state === "activated") {
              if (!tryReloadOnce()) resolve(window.crossOriginIsolated);
            }
          });
        }
        setTimeout(() => {
          if (!tryReloadOnce()) resolve(window.crossOriginIsolated);
        }, 2000);
      } catch (e) {
        console.warn("[coi] ServiceWorker registration failed:", e);
        resolve(false);
      }
    });
  })();
}
