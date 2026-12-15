/*! coi-serviceworker - COOP/COEP headers for Emscripten pthreads on static hosts (GitHub Pages) */
if (typeof window === "undefined") {
  self.addEventListener("install", () => self.skipWaiting());
  self.addEventListener("activate", (event) => event.waitUntil(self.clients.claim()));

  self.addEventListener("fetch", (event) => {
    const req = event.request;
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
    if (window.crossOriginIsolated || !("serviceWorker" in navigator)) {
      window.__GF_COI_READY = Promise.resolve(window.crossOriginIsolated);
      return;
    }

    window.__GF_COI_READY = new Promise(async (resolve) => {
      try {
        const reg = await navigator.serviceWorker.register("./coi-serviceworker.js", {
          scope: "./",
        });

        const tryReloadOnce = () => {
          if (!window.crossOriginIsolated && !sessionStorage.getItem("gf_coi_reloaded")) {
            sessionStorage.setItem("gf_coi_reloaded", "1");
            window.location.reload();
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
        setTimeout(() => resolve(window.crossOriginIsolated), 2500);
      } catch (e) {
        console.warn("[coi] ServiceWorker registration failed:", e);
        resolve(false);
      }
    });
  })();
}
