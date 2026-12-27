# Known limits, and what to keep private

- **The chats in the Claude app and on claude.ai, and Claude projects, cannot be reached.** Anthropic offers no way in for
  other devices. Only sessions started with `bridge.py claude` can be joined, while they are open.
- Joining a session uses Claude Code's channels, which Anthropic calls a research preview. It may change.
- When an agent asks a multiple-choice question, the watch shows it, but you answer it on the computer or in Telegram.
- After `/new` in Telegram, the older chat can still be used from the watch, but its replies no longer go to Telegram.
- Claude can only be reached while your PC and `bridge.py run` are on. Hermes works without the PC. While the watch sleeps
  fully, it does not receive questions.
- One recording can last a minute for Hermes. What you say after that is not kept.
- Whoever holds the watch can send messages to your agents and approve their commands. **The `hermes_token` gives full access
  to Hermes**, and it is stored unencrypted in the watch, like the Wi-Fi password, the Home Assistant token and the bridge
  password. If the watch gets lost: remove it in the Tailscale admin console, put a new `HERMES_DASHBOARD_SESSION_TOKEN` in
  `~/.hermes/.env` and restart Hermes, delete `~/.stopwatch-bridge/config.json` on the PC and run setup again.
- The speech model on the PC, for Claude, knows 25 European languages, including Dutch and English. Dutch got 112 of 122 words
  right with two computer voices. English work words in a Dutch sentence, such as "pull request", often go wrong, so read back
  before you send.
- The calendar can only be read.
- Answers appear as text. The watch does not speak yet.
- Wi-Fi on 2.4 GHz only. No networks that ask for a user name, and no pages to log in on, as in hotels and trains.
- Maps come from PDOK (© Kadaster, CC BY 4.0) in the Netherlands and OpenStreetMap elsewhere.
- Hermes is reached over HTTPS. The links to the PC and Home Assistant have no HTTPS of their own. Over Tailscale they are encrypted.
  With `tailscale = false` they are not.
- The web app shows and controls everything on the watch, so a paired browser can also send messages to your agents and answer their questions. Pairing
  needs a tap on the watch, and *Forget* on its page *Web app* removes all paired browsers.
