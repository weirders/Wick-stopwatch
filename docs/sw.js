// Keeps the page in the browser, so it also opens without internet. It asks for a newer one first, and does not wait long.
const KEEP = 'wick-1';
self.addEventListener('install', e => e.waitUntil(caches.open(KEEP).then(c => c.add(new Request('./', {cache: 'reload'}))).then(() => self.skipWaiting())));
self.addEventListener('activate', e => e.waitUntil(caches.keys().then(all => Promise.all(all.filter(k => k.startsWith('wick-') && k !== KEEP).map(k => caches.delete(k)))).then(() => self.clients.claim())));
self.addEventListener('fetch', e => {
  if (e.request.mode !== 'navigate') return;
  e.respondWith((async () => {
    const kept = await caches.open(KEEP), fresh = fetch(e.request).then(r => {
      if (r.ok) e.waitUntil(kept.put('./', r.clone()));
      return r;
    });
    fresh.catch(() => {});
    const late = new Promise(ok => setTimeout(ok, 2500));
    return (await Promise.race([fresh.catch(() => null), late])) || (await kept.match('./')) || fresh;
  })());
});
self.addEventListener('notificationclick', e => {
  e.notification.close();
  e.waitUntil(self.clients.matchAll({type: 'window'}).then(all => all[0] ? all[0].focus() : self.clients.openWindow('./')));
});
