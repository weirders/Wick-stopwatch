# Setting it up

You can leave out what you do not use. With only the Wi-Fi lines filled in, the watch starts too.

1. [Prepare the other side](#prepare-the-other-side): Hermes, Claude Code, Home Assistant
2. [Put the firmware and your settings on the watch](#on-the-watch)
3. [New versions over Wi-Fi](#new-versions-over-wi-fi)

## Prepare the other side

1. **Hermes**, on your server. This needs Hermes 1.1.0 or newer. Do it as the user that Hermes runs as.

   First see on which port Hermes serves its Webapp. Take the number at the end of the `http://127.0.0.1:` address:

   ```
   hermes webapp --status
   ```

   Is the Webapp still off? Then it will get port 9120, unless `webapp.port` in `~/.hermes/config.yaml` says otherwise. Older
   installations often use 9119. Both are fine, and so is a Webapp that listens on the Tailscale address of the server.

   Let Tailscale pass visitors from your tailnet on to that port:

   This must not show anything on port 443 yet, or the next command replaces it:

   ```
   tailscale serve status
   ```

   The next command shows your address, `https://MACHINE.TAILNET.ts.net`:

   ```
   tailscale serve --bg PORT
   ```

   The first time, Tailscale may show a link to turn on Serve and HTTPS certificates. Open it once, then repeat the command.
   Use `serve`, never `funnel`, because that one is open to the whole internet.

   Then give Hermes that address and a password for the watch, and restart it:

   ```
   printf '\nHERMES_DASHBOARD_SESSION_TOKEN=%s\n' "$(openssl rand -hex 32)" >> ~/.hermes/.env
   ```

   ```
   hermes config set webapp.enabled true
   ```

   ```
   hermes config set webapp.public_url https://MACHINE.TAILNET.ts.net
   ```

   The language you dictate in. Hermes expects English otherwise:

   ```
   hermes config set stt.language nl
   ```

   ```
   hermes gateway restart
   ```

   This should say that it is serving, still on the same port:

   ```
   hermes webapp --status
   ```

   Skip the lines you already have, for example from the Hermes app on your phone. The password goes into `settings.toml` as
   `hermes_token`. Nothing changes in Telegram. To read the password:

   ```
   grep SESSION_TOKEN ~/.hermes/.env
   ```

   To test it all on the server itself, before you look at the watch:

   ```
   curl -s -o /dev/null -w '%{http_code}\n' -H "X-Hermes-Session-Token: $(grep SESSION_TOKEN ~/.hermes/.env | cut -d= -f2)" \
     "https://MACHINE.TAILNET.ts.net/api/sessions?limit=1"
   ```

   200 is good. 401 means a wrong or missing password, 400 a wrong or missing `webapp.public_url`, and 502 a wrong port or a
   Hermes that is not running.

   From then on, open Hermes in a browser at `https://MACHINE.TAILNET.ts.net` too. On an old `http://100.x.y.z:PORT` address you
   can still log in, but Hermes then stops with "Cookie-authenticated writes must come from the Webapp's own origin".

   Rather keep that old address in the browser? Does Hermes listen on the Tailscale address itself (`hermes webapp --status` shows
   it)? Then leave out `webapp.public_url` and `tailscale serve`, and use `hermes_url = "http://100.x.y.z:PORT"`. Tailscale
   encrypts that link as well.

   Good to know: turning on HTTPS certificates puts the name of your server in a public list. Others still cannot connect.
2. **How well Hermes understands you.** Hermes turns your voice into text with the service in its own settings. Without a
   choice that is Whisper on the server itself, model `base`. That is small, and how well it knows Dutch was not tested. For a better
   one, where `medium` is better still when the server is fast:

   ```
   hermes config set stt.local.model small
   ```

   The first time, Hermes downloads it. You can also pick a service on the internet, such as Groq or OpenAI, with `stt.provider`. It then hears your recordings.
   Setting `stt.language` to `""` lets Whisper guess the language, which goes wrong more often with short sentences.
3. **Claude**, on the PC where you use Claude Code. Needs Python 3.12 or newer, Tailscale, about 1 GB of free memory and
   1.5 GB of free disk space. For Windows, see [below](#on-windows). On Mac and Linux:

   ```
   cd bridge
   ```

   ```
   python3 -m venv venv && source venv/bin/activate
   ```

   ```
   pip install -r requirements.txt
   ```

   This downloads the speech model (490 MB) and prints lines for `settings.toml`:

   ```
   python bridge.py setup
   ```

   Leave this running:

   ```
   python bridge.py run
   ```

   From then on, go to a project folder and start Claude Code like this, with the same Python:

   ```
   python PATH-TO/bridge.py claude
   ```

   Everything after
   `claude` goes to Claude Code, so `bridge.py claude --continue` picks up your last conversation there. Claude Code warns
   about "development channels" each time, because this channel is home-made. Choose "I am using this for local development".
   If it says that channels are not available, close it and start it once more. Your normal `claude` command and settings do
   not change. Adding `--remote-control` should also show the same session in the Claude app on your phone. That was not tested. What you dictate to Claude is turned into text on the PC itself.

   Only want Hermes? Skip this step and leave the `bridge_` lines out of `settings.toml`.
4. **Home Assistant**
   - Update to 2026.12.2 or newer. Older versions have a serious security problem.
   - Install the Tailscale app (add-on) and sign in. Note the `100.x.y.z` address and use it as `ha_host`.
     First check that `http://100.x.y.z:8123` opens on another device with Tailscale. If not, the watch cannot reach it either.
     Until that works you can use the local address of Home Assistant, at home only. That link is not encrypted.
   - Make a separate user called StopWatch without administrator rights. Sign in as that user, open the profile page,
     tab Security, and create a long-lived access token. If the watch gets lost, delete this token.
   - Create a label `stopwatch` and give it to your lights and garage door.
   - For your calendar: add the Google Calendar integration, see <https://www.home-assistant.io/integrations/google/>. Read-only
     access is enough. The watch shows every calendar that Home Assistant has. Want fewer? Then give the ones you do want the label
     `stopwatch`. If a shared calendar does not show up, look in Google Calendar if it is under "My calendars", because
     Home Assistant's page only promises those. Without a Google login there is the Remote Calendar integration, with the secret
     address in iCal format from the settings of the calendar. By itself that one only looks once a day.
5. Copy `settings.example.toml` to `settings.toml` and fill it in. Only the Wi-Fi lines are required, so you
   can leave out the rest first and see if Wi-Fi and Tailscale work.

## On Windows

Use the same side for everything: if you type `claude` in PowerShell, follow the first list. If you type it in a Linux (WSL)
window, follow the second. Tailscale belongs in Windows itself either way, not inside WSL.

**PowerShell.** Install Python 3.12 or newer from python.org (64-bit), then in the folder of this file:

```
cd bridge
```

```
py -m venv venv
```

```
venv\Scripts\python -m pip install -r requirements.txt
```

```
venv\Scripts\python bridge.py setup
```

```
venv\Scripts\python bridge.py run
```

Leave that window open. In another one, in your project folder, with the real path of this folder:

```
C:\PATH-TO\bridge\venv\Scripts\python C:\PATH-TO\bridge\bridge.py claude
```

**WSL 2.** In the Linux window (Ubuntu 24.04 or newer has a new enough Python), run this first, and then do
the steps for Mac and Linux above:

```
sudo apt install python3-venv
```

**Both.** Let the watch in with this command in PowerShell. You need it once, Tailscale remembers it:

```
tailscale serve --bg --tcp=8765 tcp://localhost:8765
```

Tailscale then passes the watch on to `bridge.py`, also when that runs in WSL. Only devices in your tailnet can use it, and
you need no firewall rule. If Tailscale shows a link the first time, open it to allow this. Windows must
not go to sleep while you use Claude from the watch. To undo it:

```
tailscale serve --tcp=8765 off
```

## On the watch

You need Python 3.11 or newer and a USB cable. Choose *Code*, *Download ZIP* on the first page of this repository and unpack it, or clone it. The
folder `firmware` has a ready-made build, and you can also [build it yourself](developing.md). Then, in that folder:

```
pip install "esptool>=5" pyserial
```

```
python setup.py flash
```

```
python setup.py settings
```

On Windows, type `py` instead of `python`, and `py -m pip` instead of `pip`. Do this in PowerShell, not in WSL, because WSL
does not see the USB port.

The watch restarts, connects to Wi-Fi and shows a QR code. Scan it, and approve the watch in Tailscale. Then turn off key
expiry for it in the Tailscale admin console, or it has to log in again after a while. MicroLink's author tested the QR
login with Headscale only. If it fails, put an auth key in `settings.toml` and send the settings again.

## New versions over Wi-Fi

`setup.py flash` also gives the watch a key, so this PC may replace the firmware over Wi-Fi from then on. After that you do not need the cable, and you do not
have to unpack anything. With a clone of this repository, get the newest files and send the firmware from it:

```
git pull
```

```
python setup.py update --from firmware/stopwatch-remote.bin
```

If you got a `stopwatch-remote.zip` instead, leave it in your downloads or put it in this folder or up to two folders higher, and run in this folder:

```
python setup.py update
```

It takes the newest `stopwatch-remote` zip from those places, finds the watch, sends the firmware and brings this folder up to date.
Your `settings.toml` stays as it is.

- The watch has to be awake, and on the same Wi-Fi as the PC or on Tailscale. It cannot be reached on the pages *PC remote* and *Nearby*, because it switches Wi-Fi off there when it needs to.
- It shows how far it is, checks the file, and restarts. The old version stays until the new one is complete, so a lost connection does no harm.
- When the new version crashes before it has run for a minute, or ten seconds with a connection, the watch goes back to the old one and says so.
- The key is in `.stopwatch-remote.json` in your user folder. Whoever has that file can put other firmware on the watch, so keep it private. With another PC, connect
  the watch over USB once:

```
python setup.py pair
```

- The watch is not found? Give its address, which your router and Tailscale show:

```
python setup.py update --host 192.168.1.50
```
