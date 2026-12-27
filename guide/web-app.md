# The web app

One web page, [`docs/index.html`](../docs/index.html), that talks to the watch over Bluetooth, straight from the browser. There is no server and no account, and nothing to install.

![The web app on a laptop and on a phone](pictures/web-app.png)

- **Watch**: the screen of the watch, about five times a second at most. Tap and swipe on it, and use its two buttons.
- **Chat**: read your Hermes and Claude chats, type a message, and answer with Allow or Deny.
- **Time**: start, pause and stop timers, and set alarms.
- **Settings**: brightness, volume, the buzz before an appointment and the switches of the watch.
- **Alerts**: the doorbell, timers, alarms, appointments, somebody who sets off and your agents, with a sound. They can also be read aloud, or shown as a notification.

It works in Chrome and Edge on Android, Windows, macOS and ChromeOS. Safari and Firefox have no Web Bluetooth, so an iPhone or iPad cannot use it.

> This is a try-out. It was tested in Chrome against the simulator, not yet with the Bluetooth radio of a real watch.

## Hosting it on GitHub Pages

Open *Settings*, *Pages* in this repository. Choose *Deploy from a branch*, then the branch `main` and the folder `/docs`, and save. After a minute the app is at
`https://OWNER.github.io/REPOSITORY/`. For this repository that is <https://weirders.github.io/wick-stopwatch/>.

Anyone can open that page, and that is fine: it holds nothing of yours. What it knows about your watch stays in your own browser.

## Connecting

1. On the watch, open the page *Web app* and tap *Turn on*.
2. In the browser, tap *Connect* and choose *Wick web app*.
3. The first time both show a number. If it is the same, tap *Yes* on the watch.

After that this browser is known, and no number is needed. The link stays on when you go to another page of the watch, until you turn it off there. The browser asks you
to choose the watch again each time you open or reload the page. While the page stays open, it reconnects by itself.

The watch remembers four browsers. *Forget* on its page removes them all. *Forget the watch* in the app removes the key from that browser.

## Without internet

Open the page once with internet. The browser keeps it, with the help of the small file `sw.js` next to it, and it opens on a plane as well. The Settings tab says whether that worked. Your alerts and the last state
of the watch are kept in the browser too.

On a laptop, *Save this page as a file* gives you the page as one HTML file that you can open directly. The browser sees that as another place, so pair it once more. On a phone
use the web address.

## Good to know

- Bluetooth on the watch does one thing at a time. The pages *PC remote* and *Nearby* take it over, and the app comes back after that.
- One browser at a time.
- The app gets alerts only while it is connected. Phones put pages in the background to sleep, so with the screen of the phone off do not count on it.
- The recording of a spoken timer message is not sent to the app. The app plays its own chime.
- While the link is on, the watch does not sleep fully, so the battery empties faster.
- Everything after the first hello is encrypted, see [how](developing.md#the-web-app-and-the-watch).
