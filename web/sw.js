// SPDX-License-Identifier: AGPL-3.0-or-later
// sw.js — Offline cache for the tiny EL15-Open WebBLE PWA loader shell
const CACHE = 'el15-pwa-v1';
const ASSETS = ['./', './index.html', './manifest.json', './console.html'];

self.addEventListener('install', ev => {
  ev.waitUntil(caches.open(CACHE).then(c => c.addAll(ASSETS)).then(() => self.skipWaiting()));
});

self.addEventListener('activate', ev => {
  ev.waitUntil(
    caches.keys()
      .then(keys => Promise.all(keys.filter(k => k !== CACHE).map(k => caches.delete(k))))
      .then(() => self.clients.claim())
  );
});

self.addEventListener('fetch', ev => {
  if (ev.request.method !== 'GET') return;
  ev.respondWith(
    caches.match(ev.request).then(hit => hit || fetch(ev.request).catch(() => caches.match('./index.html')))
  );
});
