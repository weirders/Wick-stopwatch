# Wick StopWatch

Firmware for the [M5Stack StopWatch](https://docs.m5stack.com/en/core/StopWatch) (C152), a round ESP32-S3 watch with a touch screen. Wick the candle lives on the screen, and helps you with your home, your AI agents and a drawer full of small tools.

![Some of the screens](guide/pictures/screens.png)

- **Home Assistant**: lights, garage door, doorbell, people on a map, calendar and weather
- **AI agents**: talk to your Hermes chats and your running Claude Code sessions. Hold a button, dictate, read back what was heard, send it, and answer questions such as
  "may I run this command?"
- **Time**: clock, up to five timers with a message in your own voice, alarm clock, stopwatch with laps, a buzz before an appointment
- **PC remote**: mute, volume and a presentation mode, over Bluetooth
- **Tools**: knife angle for sharpening, spirit level, vibration meter
- **Radio**: finds trackers, drones, cameras and Wi-Fi networks nearby, keeps a log, and scans your own network
- **Wick**: a small pet with a character, who also puts on his raincoat when it will rain
- **Web app**: control the watch from your phone or laptop, also without internet

It reaches your devices through Tailscale, so it also works away from home. Everything is optional: use Home Assistant without the agents, or the other way around.

## Start here

| | |
|---|---|
| [Setting it up](guide/setup.md) | Home Assistant, Hermes, Claude Code, and getting it on the watch |
| [Using it](guide/using.md) | The buttons and every page |
| [The web app](guide/web-app.md) | Turning on GitHub Pages, connecting, working offline |
| [Known limits](guide/limits.md) | What it cannot do, and what to do when you lose the watch |
| [Changing and building it](guide/developing.md) | Where everything is, the simulator, the Bluetooth protocol |
| [Licences](LICENCES.md) | GPL-3.0 for this project, and those of the parts made by others |

The short version, with a USB cable: choose *Code*, *Download ZIP* above and unpack it, or clone this repository. The folder `firmware` has a ready-made build. On Windows, type `py` instead of `python`:

```
pip install "esptool>=5" pyserial
```

```
python setup.py flash
```

Copy `settings.example.toml` to `settings.toml`, fill in your Wi-Fi, and send it:

```
python setup.py settings
```

**Never put `settings.toml` in a public place.** It holds your passwords. Git leaves it out here.

## How it connects

StopWatch --Tailscale--> Hermes on your server: its chats, Telegram included, and speech-to-text
              --Tailscale--> your PC (bridge.py) --> Claude Code sessions
              --Tailscale--> Home Assistant --> lights, garage door, people
              --internet---> map pictures

Nothing of this project runs on the server. The watch uses the Webapp connection that is part of Hermes, the same one its
own apps use. Claude Code has no such connection, so it needs the small helper `bridge.py` on the PC.

[MicroLink](https://github.com/CamM2325/microlink) is the small Tailscale. It is unofficial and its author calls it beta.
This project adds one thing to it, in `patches`: the watch also uses the relay of the device it wants to reach, so it reaches a computer behind a home router from a
phone's hotspot. It reaches devices that run Tailscale themselves. It cannot use a subnet router, so your server,
your PC and Home Assistant all need Tailscale. The exception is a device on the same Wi-Fi as the watch: its local address
(such as `192.168.1.20`) works too, but only there.

## Status

Works on a real watch: Wi-Fi, Tailscale, Home Assistant, the Hermes chats and dictating to them, the PC remote, the timers and scanning on the Nearby page.

Tested in the simulator only: updates over Wi-Fi, the web app, the page menu, the alarm clock, the buzz before an appointment, the doorbell, Wick's raincoat, the monsters and the USB drive of Nearby,
Claude Code on the watch, the messages about movement, the stopwatch, the calendar, Wick as a pet, the knife angle, the spirit level, the vibration meter and the Network page. How long the battery lasts was not measured.

This is a hobby project. It is not made or supported by M5Stack, Home Assistant, Tailscale, Nous Research or Anthropic.

## Licence

[GPL-3.0](LICENSE). The parts made by others keep their own, see [the overview](LICENCES.md).
