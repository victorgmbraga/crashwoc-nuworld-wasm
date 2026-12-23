// Offline: the program's files, never the player's. It also adds the isolation headers for hosts that cannot (GitHub Pages).
const VERSION = '@VERSION@';
const FILES = [/*@FILES@*/];
const CACHE = `nuworld-${VERSION}`;

function isolated(response) {
  if (!response || response.type === 'opaque' || response.status === 0) {
    return response;
  }
  const headers = new Headers(response.headers);
  headers.set('Cross-Origin-Opener-Policy', 'same-origin');
  headers.set('Cross-Origin-Embedder-Policy', 'require-corp');
  headers.set('Cross-Origin-Resource-Policy', 'same-origin');
  return new Response(response.body, { status: response.status, statusText: response.statusText, headers });
}

addEventListener('install', (event) => {
  event.waitUntil((async () => {
    const cache = await caches.open(CACHE);
    await cache.addAll(FILES.map((file) => new Request(file, { cache: 'reload' })));
  })());
});

// A new version waits until the page asks for it: an open page must not get files of two versions.
addEventListener('message', (event) => event.data === 'switch' && skipWaiting());

addEventListener('activate', (event) => {
  event.waitUntil((async () => {
    for (const name of await caches.keys()) {
      if (name.startsWith('nuworld-') && name !== CACHE) {
        await caches.delete(name);
      }
    }
    await clients.claim();
  })());
});

addEventListener('fetch', (event) => {
  const { request } = event, url = new URL(request.url);
  if (request.method !== 'GET' || url.origin !== location.origin) {
    return;
  }
  event.respondWith((async () => {
    const cache = await caches.open(CACHE);
    const hit = await cache.match(request, { ignoreSearch: true }) ||
      (request.mode === 'navigate' && await cache.match('./', { ignoreSearch: true }));
    return isolated(hit || await fetch(request));
  })());
});
