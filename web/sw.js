// Service worker de la version web: que se pueda abrir sin red (en la pista no suele haber).
// - Al instalarse guarda todos los ficheros (FILES) en una cache con el nombre de esta version (BUILD).
// - Sirve primero lo guardado; lo de fuera (otros dominios) va a la red.
// - Una version nueva se instala al lado y espera a que se cierren las ventanas de la vieja (sin skipWaiting): asi
//   una pagina abierta nunca mezcla el .js de una version con el .wasm de otra. Al activarse borra las caches viejas.
// - O antes, si una pagina lo pide (su boton "Update", index.html): toma el mando y las paginas abiertas se recargan.
// - Lo que sirve lleva las cabeceras que aislan la pagina (COOP y COEP): sin ellas el navegador no da memoria
//   compartida entre hilos, y la radio del adaptador (web/radio) la necesita. GitHub Pages no deja ponerlas, asi que
//   la primera visita, que viene de la red, no esta aislada: la siguiente carga, si.
// scripts/package-web.sh pone BUILD (un resumen de los ficheros) y FILES.
const BUILD = '__BUILD__';
const FILES = __FILES__;
const CACHE = 'fpv-pitscope-' + BUILD;

self.addEventListener('install', (event) => {
  event.waitUntil(caches.open(CACHE).then((c) => c.addAll(FILES.map((f) => new Request(f, {cache: 'reload'})))));
});

self.addEventListener('activate', (event) => {
  event.waitUntil((async () => {
    for (const k of await caches.keys())
      if (k.startsWith('fpv-pitscope-') && k !== CACHE) await caches.delete(k);
    await self.clients.claim();  // la primera vez, esta misma pagina ya queda guardada para la siguiente
  })());
});

self.addEventListener('message', (event) => {
  if (event.data === 'update') self.skipWaiting();
});

function isolated(r) {
  if (!r.ok) return r;  // una redireccion o un error, como vienen
  const headers = new Headers(r.headers);
  headers.set('Cross-Origin-Opener-Policy', 'same-origin');
  headers.set('Cross-Origin-Embedder-Policy', 'require-corp');
  return new Response(r.body, {status: r.status, statusText: r.statusText, headers});
}

self.addEventListener('fetch', (event) => {
  const r = event.request;
  if (r.method !== 'GET' || new URL(r.url).origin !== self.location.origin) return;
  event.respondWith((async () => {
    const cache = await caches.open(CACHE);
    const hit = await cache.match(r, {ignoreSearch: r.mode === 'navigate'});
    return isolated(hit || await fetch(r));
  })());
});
