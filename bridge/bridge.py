#!/usr/bin/env python3
"""Links the StopWatch to the Claude Code sessions on this computer.

    python bridge.py setup          # once: makes the password and downloads the speech model
    python bridge.py run            # keep this running, the watch connects to it
    python bridge.py claude         # start (or --continue, --resume) a Claude session the watch can join

Everything after "claude" is passed on to Claude Code. Speech is turned into text here. Hermes does not need this: the
watch talks to it directly.
"""
import asyncio, hmac, json, os, pathlib, platform, re, secrets, shutil, signal, subprocess, sys, tarfile, time, urllib.request

HOME = pathlib.Path(os.environ.get("STOPWATCH_BRIDGE_HOME", pathlib.Path.home() / ".stopwatch-bridge"))
CONFIG = HOME / "config.json"
MODEL = "sherpa-onnx-nemo-parakeet-tdt-0.6b-v3-int8"  # 25 European languages, Dutch and English included
MODEL_URL = f"https://github.com/k2-fsa/sherpa-onnx/releases/download/asr-models/{MODEL}.tar.bz2"
MAX_LINES, MAX_TEXT, MAX_AUDIO = 14, 1500, 16000 * 2 * 60
INSTRUCTIONS = (
    "Messages from the stopwatch channel are written by the user, who dictates them on a small watch. Speech recognition "
    "can mishear a word, so ask when something important is unclear. Answer as you normally do, in plain text. The watch "
    "shows your normal replies, so keep them short after such a message. There is no reply tool.")


def config():
    try:
        return json.loads(CONFIG.read_text(encoding="utf8"))
    except FileNotFoundError:
        sys.exit('Run "python bridge.py setup" first.')


def clip(text, n=MAX_TEXT):
    text = text.strip()
    return text if len(text) <= n else text[: n - 1].rstrip() + "…"


# ---- What the watch sees ---------------------------------------------------------------------

class Chat:
    """One Claude Code session."""

    def __init__(self, id, title):
        self.id, self.title = id, title
        self.lines = []        # {"me": bool, "text": str, "key": message id or None}
        self.busy = False
        self.session = ""
        self.channel = None    # websocket of the channel process
        self.sent = []         # texts from the watch that Claude has not confirmed yet

    def add(self, me, text, key=None):
        text = clip(text)
        if not text:
            return
        for line in self.lines:
            if key and line["key"] == key:
                line["text"] = text
                return
        self.lines.append({"me": me, "text": text, "key": key})
        del self.lines[:-MAX_LINES]


class Hub:
    def __init__(self, cfg, speech):
        self.cfg, self.speech = cfg, speech
        self.chats = {}        # id -> Chat, in the order the watch shows them
        self.asks = {}         # id -> question that waits for an answer
        self.parts = {}        # message id -> {index: text}, for messages that arrive in pieces
        self.watches = {}      # websocket -> id of the open chat
        self.last = {}         # (websocket, message type) -> last text sent

    # ---- To the watch

    async def send(self, ws, **m):
        text = json.dumps(m, ensure_ascii=False)
        if m["t"] in ("chats", "lines", "asks"):  # skip what this watch already shows, its radio costs battery
            if self.last.get((ws, m["t"])) == text:
                return
            self.last[ws, m["t"]] = text
        try:
            await ws.send_str(text)
        except (ConnectionError, RuntimeError):
            pass

    async def tell_all(self, **m):
        for ws in list(self.watches):
            await self.send(ws, **m)

    async def push_chats(self, ws=None):
        chats = [{"id": c.id, "title": c.title, "busy": c.busy} for c in self.chats.values()]
        for w in [ws] if ws else list(self.watches):
            await self.send(w, t="chats", chats=chats)

    async def push_lines(self, chat):
        for ws, open_id in list(self.watches.items()):
            if open_id == chat.id:
                await self.send(ws, t="lines", chat=chat.id, lines=[{"me": l["me"], "text": l["text"]} for l in chat.lines])

    async def push_asks(self, ws=None):
        asks = [{k: a[k] for k in ("id", "chat", "title", "text", "answer")} for a in self.asks.values()]
        for w in [ws] if ws else list(self.watches):
            await self.send(w, t="asks", asks=asks)

    async def drop_asks(self, test):
        gone = [k for k, a in self.asks.items() if test(a)]
        for k in gone:
            del self.asks[k]
        if gone:
            await self.push_asks()

    # ---- From the watch

    async def watch(self, request):
        from aiohttp import web, WSMsgType
        if "Origin" in request.headers:  # a web page has no business here
            return web.Response(status=403)
        ws = web.WebSocketResponse(heartbeat=30, max_msg_size=64 * 1024)
        await ws.prepare(request)
        try:
            hello = json.loads((await ws.receive(timeout=10)).data)
            ok = hmac.compare_digest(str(hello.get("token", "")).encode(), self.cfg["token"].encode())
        except (ValueError, TypeError, AttributeError, asyncio.TimeoutError):
            ok = False
        if not ok:
            await self.send(ws, t="denied")
            await ws.close()
            return ws
        self.watches[ws] = ""
        audio = None
        try:
            await self.push_chats(ws)
            await self.push_asks(ws)
            async for msg in ws:
                if msg.type == WSMsgType.BINARY:
                    if audio is not None and len(audio) < MAX_AUDIO:
                        audio += msg.data
                    continue
                if msg.type != WSMsgType.TEXT:
                    break
                m = json.loads(msg.data)
                kind, chat = m.get("t"), self.chats.get(m.get("chat"))
                if kind == "ping":
                    await self.send(ws, t="pong")
                elif kind == "rec":
                    audio = bytearray()
                elif kind == "rec_cancel":
                    audio = None
                elif kind == "rec_end" and audio is not None:
                    sound, audio = bytes(audio), None
                    spawn(self.hear(ws, sound, m.get("n")))
                elif kind == "open" and chat:
                    self.watches[ws] = chat.id
                    await self.push_lines(chat)
                elif kind == "send" and chat and str(m.get("text", "")).strip():
                    spawn(self.deliver(chat, m["text"].strip()))
                elif kind == "answer":
                    spawn(self.answer(m.get("id"), bool(m.get("allow"))))
        finally:
            del self.watches[ws]
            self.last = {k: v for k, v in self.last.items() if k[0] is not ws}
        return ws

    async def hear(self, ws, sound, n):
        try:
            text = await asyncio.get_running_loop().run_in_executor(None, self.speech.text, sound)
            await self.send(ws, t="heard", n=n, text=text)
        except Exception as e:
            print("speech:", e)
            await self.send(ws, t="error", text="Speech recognition failed on the bridge")

    async def deliver(self, chat, text):
        if not chat.channel:
            return await self.tell_all(t="error", text="That Claude session is closed")
        entry = {"text": text}
        chat.sent.append(entry)
        await self.send(chat.channel, t="say", text=text)
        # Claude Code does not confirm channel messages. Its own hook does, when the message becomes a prompt.
        await asyncio.sleep(12)
        while chat.busy and entry in chat.sent:
            await asyncio.sleep(1)
        if entry in chat.sent:
            await asyncio.sleep(2)
        if entry in chat.sent:
            chat.sent.remove(entry)
            await self.tell_all(t="error", text="Claude did not take the message. Was the session started with bridge.py claude?")

    async def answer(self, id, allow):
        ask = self.asks.get(id)
        if not ask or not ask["answer"]:
            return
        chat = self.chats.get(ask["chat"])
        if chat and chat.channel:
            await self.send(chat.channel, t="verdict", id=ask["request"], allow=allow)
        await self.drop_asks(lambda a: a is ask)

    # ---- Claude Code

    def allowed(self, request):
        given = request.headers.get("Authorization", "").removeprefix("Bearer ")
        return "Origin" not in request.headers and hmac.compare_digest(given.encode(), self.cfg["token"].encode())

    def claude_chat(self, link, cwd):
        id = "c" + link
        if id not in self.chats:
            chat = Chat(id, pathlib.PurePath(cwd or "").name or "Claude")
            self.chats = {id: chat, **self.chats}  # the newest session comes first
        return self.chats[id]

    async def channel(self, request):
        """The channel process that Claude Code starts next to a session."""
        from aiohttp import web, WSMsgType
        if not self.allowed(request):
            return web.Response(status=403)
        ws = web.WebSocketResponse(heartbeat=30)
        await ws.prepare(request)
        chat = self.claude_chat(request.query["link"], request.query.get("cwd"))
        chat.channel = ws
        await self.push_chats()
        try:
            async for msg in ws:
                if msg.type != WSMsgType.TEXT:
                    break
                m = json.loads(msg.data)
                if m["t"] == "permission":
                    text = f"{m.get('description') or ''}\n{readable(m.get('input_preview') or '')}"
                    key = chat.id + m["request_id"]
                    self.asks[key] = {"id": key, "chat": chat.id, "title": m.get("tool_name", "Permission"),
                                      "text": clip(text, 500), "answer": True, "request": m["request_id"], "tool": m.get("tool_name")}
                    await self.push_asks()
        finally:
            if chat.channel is ws:  # the session ended
                self.chats.pop(chat.id, None)
                await self.drop_asks(lambda a: a["chat"] == chat.id)
                await self.push_chats()
        return ws

    async def hook(self, request):
        """Events of a session: what was asked, what Claude answered, what waits for the user."""
        from aiohttp import web
        if not self.allowed(request):
            return web.Response(status=403)
        e = await request.json()
        name = e.get("hook_event_name")
        if e.get("agent_id"):  # subagents talk to Claude, not to the user
            return web.Response()
        chat = self.claude_chat(request.query["link"], e.get("cwd"))
        if chat.session != e.get("session_id"):
            if "lines" in e:  # the hook sends the conversation so far with most events
                chat.session, chat.lines = e.get("session_id"), e["lines"]
            elif chat.session:
                chat.session, chat.lines = "", []
            await self.push_lines(chat)
        if name == "UserPromptSubmit":
            text, from_watch = user_text(e.get("prompt") or "")
            for entry in list(chat.sent):
                if entry["text"] in text:
                    chat.sent.remove(entry)
            if text:
                chat.add(True, text, e.get("prompt_id") if not from_watch else None)
            chat.busy = True
            await self.drop_asks(lambda a: a["chat"] == chat.id)
        elif name == "MessageDisplay":
            parts = self.parts.setdefault(e.get("message_id"), {})
            parts[e.get("index", 0)] = e.get("delta") or ""
            chat.add(False, "".join(parts[i] for i in sorted(parts)), e.get("message_id"))
            while len(self.parts) > 20:
                self.parts.pop(next(iter(self.parts)))
        elif name == "Stop":
            last = clip(e.get("last_assistant_message") or "")
            shown = [l for l in chat.lines if not l["me"]]
            if last and not (shown and squash(shown[-1]["text"]) == squash(last)):
                chat.add(False, last)
            chat.busy = False
            await self.drop_asks(lambda a: a["chat"] == chat.id)
        elif name == "StopFailure":
            chat.busy = False
            chat.add(False, "Claude stopped with an error. See your computer.")
        elif name == "Notification":  # idle: also comes after an interrupted answer, which has no Stop event
            chat.busy = False
        elif name == "PreToolUse":  # only registered for AskUserQuestion
            for i, q in enumerate(e.get("tool_input", {}).get("questions", [])):
                options = "".join(f"\n• {o.get('label', '')}" for o in q.get("options", []))
                key = f"{chat.id}q{e.get('tool_use_id')}{i}"
                self.asks[key] = {"id": key, "chat": chat.id, "title": "Claude asks", "answer": False,
                                  "text": clip(q.get("question", "") + options, 500), "tool": "AskUserQuestion"}
            await self.push_asks()
        elif name in ("PostToolUse", "PostToolUseFailure", "PermissionDenied"):  # answered at the computer
            await self.drop_asks(lambda a: a["chat"] == chat.id and a.get("tool") == e.get("tool_name"))
        await self.push_lines(chat)
        await self.push_chats()
        return web.Response()


tasks = set()


def spawn(coroutine):
    task = asyncio.ensure_future(coroutine)
    tasks.add(task)
    task.add_done_callback(tasks.discard)


def readable(preview):
    """The command or file out of a tool's input. The preview is JSON, cut off when it is long."""
    try:
        d = json.loads(preview)
        for key in ("command", "file_path", "url", "query", "path"):
            if isinstance(d.get(key), str):
                return d[key]
    except (ValueError, AttributeError):
        pass
    return preview


def squash(text):
    return re.sub(r"\s+", " ", text).strip()


def user_text(prompt):
    """What the user typed or dictated, and whether it came from the watch. Text made by Claude Code itself gives ""."""
    m = re.search(r'<channel[^>]*source="(?:[^"]*:)?stopwatch"[^>]*>\s*(.*?)\s*</channel>', prompt, re.S)
    if m:
        return m[1], True
    return ("" if re.match(r"\s*<[a-z][\w-]*[ >]", prompt) else prompt), False


def read_transcript(path):
    """The last lines of a conversation that already existed. The file format is not documented, so any surprise means no lines."""
    lines = []
    try:
        with open(path, "rb") as f:
            f.seek(max(0, os.path.getsize(path) - 400_000))
            for raw in f.read().decode("utf8", "ignore").splitlines():
                try:
                    e = json.loads(raw)
                except ValueError:
                    continue
                if e.get("type") not in ("user", "assistant") or e.get("isSidechain"):
                    continue
                if e.get("isMeta") and (e.get("origin") or {}).get("kind") != "channel":  # messages from the watch count
                    continue
                content = e["message"]["content"]
                if isinstance(content, list):
                    content = "\n".join(b["text"] for b in content if b.get("type") == "text")
                me = e["type"] == "user"
                text = clip(user_text(content)[0] if me else content)
                if text:
                    lines.append({"me": me, "text": text, "key": None})
    except (OSError, TypeError, KeyError, AttributeError):
        pass
    return lines[-MAX_LINES:]


class Speech:
    def __init__(self):
        import sherpa_onnx
        d = HOME / MODEL
        if not (d / "tokens.txt").exists():
            sys.exit('The speech model is missing. Run "python bridge.py setup" again.')
        self.rec = sherpa_onnx.OfflineRecognizer.from_transducer(
            encoder=str(d / "encoder.int8.onnx"), decoder=str(d / "decoder.int8.onnx"), joiner=str(d / "joiner.int8.onnx"),
            tokens=str(d / "tokens.txt"), num_threads=min(4, os.cpu_count() or 2), model_type="nemo_transducer")

    def text(self, pcm):
        import numpy as np
        if len(pcm) < 16000 * 2 * 0.3:  # too short to hold a word
            return ""
        s = self.rec.create_stream()
        s.accept_waveform(16000, np.frombuffer(pcm[: len(pcm) // 2 * 2], dtype="<i2").astype("float32") / 32768)
        self.rec.decode_stream(s)
        return s.result.text.strip()


# ---- Commands --------------------------------------------------------------------------------

WINDOWS = os.name == "nt"
WSL = "microsoft" in platform.release().lower()
# On Windows, Tailscale hands the connection to 127.0.0.1. That needs no firewall rule, and it reaches WSL as well.
THROUGH_SERVE = WINDOWS or WSL


def tailscale(*args):
    """The output of a Tailscale command, or "" when that did not work. From WSL this asks the Tailscale of Windows."""
    names = ["tailscale", r"C:\Program Files\Tailscale\tailscale.exe", "/Applications/Tailscale.app/Contents/MacOS/Tailscale"]
    if WSL:
        names = ["tailscale.exe", "/mnt/c/Program Files/Tailscale/tailscale.exe"]
    for exe in names:
        try:
            r = subprocess.run([exe, *args], capture_output=True, text=True, encoding="utf8", errors="replace", timeout=10)
            if r.returncode == 0:
                return r.stdout.strip()
        except (OSError, subprocess.TimeoutExpired):
            pass
    return ""


def tailnet_ip():
    return (tailscale("ip", "-4").split() or [""])[0]


def serve_hint(port):
    """What still has to be done in Windows before the watch can connect, or ""."""
    if not THROUGH_SERVE or f":{port}" in tailscale("serve", "status"):
        return ""
    return ("Let the watch in. Run this once in PowerShell, Tailscale remembers it:\n\n"
            f"    tailscale serve --bg --tcp={port} tcp://localhost:{port}\n")


def save(cfg):
    HOME.mkdir(mode=0o700, exist_ok=True)
    with open(os.open(CONFIG, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), "w", encoding="utf8") as f:
        json.dump(cfg, f, indent=2)


def setup(args):
    import argparse
    p = argparse.ArgumentParser(prog="bridge.py setup")
    p.add_argument("--listen", help="address to listen on, if this computer has no Tailscale")
    a = p.parse_args(args)
    cfg = json.loads(CONFIG.read_text(encoding="utf8")) if CONFIG.exists() else {}
    cfg.setdefault("token", secrets.token_urlsafe(24))
    cfg.setdefault("port", 8765)
    if a.listen is not None:
        cfg["listen"] = a.listen
    save(cfg)
    if not (HOME / MODEL / "tokens.txt").exists():
        print("Downloading the speech model (about 490 MB) ...")
        archive = HOME / "model.tar.bz2"
        urllib.request.urlretrieve(MODEL_URL, archive)
        with tarfile.open(archive) as t:
            t.extractall(HOME, filter="data")
        archive.unlink()
    host = cfg.get("listen") or tailnet_ip()
    print("Ready. Put these lines in the settings.toml of the watch:\n")
    # "Every address" is something to listen on, not something to connect to.
    host = "" if host == "0.0.0.0" else host
    print(f'bridge_host = "{host or "the Tailscale address of this computer"}"\nbridge_port = {cfg["port"]}\nbridge_token = "{cfg["token"]}"\n')
    if not cfg.get("listen"):
        print(serve_hint(cfg["port"]))


async def serve(cfg, speech):
    from aiohttp import web
    hub = Hub(cfg, speech)
    app = web.Application(client_max_size=8 * 1024 * 1024)
    app.router.add_get("/watch", hub.watch)
    app.router.add_get("/channel", hub.channel)
    app.router.add_post("/hook", hub.hook)
    runner = web.AppRunner(app, access_log=None)
    await runner.setup()

    async def listen(host):
        try:
            await web.TCPSite(runner, host, cfg["port"]).start()
        except OSError as e:
            sys.exit(f"Cannot listen on {host}:{cfg['port']}. Is bridge.py already running? ({e.strerror})")
        print(f"Listening on {host}:{cfg['port']}", flush=True)

    async def listen_on_tailnet():  # after a restart of the computer, Tailscale can be later than this script
        while not (ip := await asyncio.to_thread(tailnet_ip)):
            await asyncio.sleep(10)
        await listen(ip)

    await listen("127.0.0.1")
    if cfg.get("listen"):
        if cfg["listen"] != "127.0.0.1":
            await listen(cfg["listen"])
    elif THROUGH_SERVE:
        print(serve_hint(cfg["port"]) or "The watch comes in through Tailscale.")
    else:
        if not tailnet_ip():
            print("Tailscale is not running, so the watch cannot reach this computer yet. I keep trying.", flush=True)
        spawn(listen_on_tailnet())
    await asyncio.Event().wait()


def run_claude(args):
    """Starts Claude Code with the channel and the hooks for this one session. Nothing global is changed."""
    config()
    exe = shutil.which("claude")
    if not exe:
        sys.exit("Claude Code is not installed, or not on the PATH.")
    me = str(pathlib.Path(__file__).resolve())
    def hook(background=True, **extra):
        return [{**extra, "hooks": [{"type": "command", "command": sys.executable, "args": [me, "hook"], "timeout": 5,
                                     **({"async": True} if background else {})}]}]
    events = {"SessionStart": hook(), "UserPromptSubmit": hook(False), "MessageDisplay": hook(), "Stop": hook(False),
              "StopFailure": hook(), "PreToolUse": hook(matcher="AskUserQuestion"), "PostToolUse": hook(),
              "PostToolUseFailure": hook(), "PermissionDenied": hook(),
              "Notification": hook(matcher="idle_prompt")}
    servers = {"stopwatch": {"command": sys.executable, "args": [me, "channel"]}}
    # As files, because Windows can damage quotes on a command line.
    settings, mcp = HOME / "claude-settings.json", HOME / "claude-mcp.json"
    settings.write_text(json.dumps({"hooks": events}, indent=2), encoding="utf8")
    mcp.write_text(json.dumps({"mcpServers": servers}, indent=2), encoding="utf8")
    env = {**os.environ, "STOPWATCH_LINK": secrets.token_hex(6)}  # ties the hooks and the channel of a session together
    cmd = [exe, "--settings", str(settings), "--mcp-config", str(mcp),
           "--dangerously-load-development-channels", "server:stopwatch", *args]
    if WINDOWS:
        signal.signal(signal.SIGINT, lambda *_: None)  # Ctrl+C is for Claude, not for this script
        sys.exit(subprocess.call(cmd, env=env))
    os.execve(exe, cmd, env)


def bridge_url(cfg):
    return f"http://127.0.0.1:{cfg['port']}"


def run_hook():
    """Passes one event to the bridge. Never gets in the way of Claude: no output, and no error if the bridge is off."""
    try:
        cfg = json.loads(CONFIG.read_text(encoding="utf8"))
        event = json.loads(sys.stdin.buffer.read())
        if event.get("hook_event_name") != "MessageDisplay":  # that one comes often
            event["lines"] = read_transcript(event.get("transcript_path"))
        req = urllib.request.Request(f"{bridge_url(cfg)}/hook?link={os.environ['STOPWATCH_LINK']}", data=json.dumps(event).encode(),
                                     headers={"Authorization": "Bearer " + cfg["token"], "Content-Type": "application/json"})
        urllib.request.build_opener(urllib.request.ProxyHandler({})).open(req, timeout=2).read()
    except Exception:
        pass


async def run_channel():
    """The MCP server that Claude Code starts. It passes messages between the session and the bridge."""
    import aiohttp
    cfg, link = config(), os.environ.get("STOPWATCH_LINK", "")
    bridge = None
    sys.stdin.reconfigure(encoding="utf8")  # Windows would use an old code page
    sys.stdout.reconfigure(encoding="utf8", newline="\n")

    def out(**m):
        sys.stdout.write(json.dumps({"jsonrpc": "2.0", **m}) + "\n")
        sys.stdout.flush()

    async def from_claude():
        nonlocal bridge
        while line := await asyncio.get_running_loop().run_in_executor(None, sys.stdin.readline):
            m = json.loads(line)
            method, id, params = m.get("method"), m.get("id"), m.get("params") or {}
            if method == "initialize":
                out(id=id, result={"protocolVersion": "2025-11-25", "serverInfo": {"name": "stopwatch", "version": "1.0.0"},
                                   "capabilities": {"experimental": {"claude/channel": {}, "claude/channel/permission": {}}},
                                   "instructions": INSTRUCTIONS})
            elif method == "ping":
                out(id=id, result={})
            elif method == "notifications/claude/channel/permission_request" and bridge:
                await bridge.send_str(json.dumps({**params, "t": "permission"}))
            elif method and id is not None:
                out(id=id, error={"code": -32601, "message": "Method not found"})

    async def from_bridge():
        nonlocal bridge
        url = bridge_url(cfg) + "/channel"
        async with aiohttp.ClientSession(headers={"Authorization": "Bearer " + cfg["token"]}) as http:
            while True:  # the bridge may start later, or restart
                try:
                    async with http.ws_connect(url, params={"link": link, "cwd": os.getcwd()}, heartbeat=30) as bridge:
                        async for msg in bridge:
                            m = json.loads(msg.data)
                            if m["t"] == "say":
                                out(method="notifications/claude/channel", params={"content": m["text"], "meta": {"from": "watch"}})
                            elif m["t"] == "verdict":
                                out(method="notifications/claude/channel/permission",
                                    params={"request_id": m["id"], "behavior": "allow" if m["allow"] else "deny"})
                except (aiohttp.ClientError, OSError, ValueError, TypeError):
                    pass
                bridge = None
                await asyncio.sleep(3)

    if not link:  # started without "bridge.py claude"
        return await from_claude()
    link_task = asyncio.ensure_future(from_bridge())
    await from_claude()
    link_task.cancel()


def main():
    if sys.version_info < (3, 12):
        sys.exit("This needs Python 3.12 or newer.")
    command, args = (sys.argv + [""])[1], sys.argv[2:]
    if command == "setup":
        setup(args)
    elif command == "run":
        try:
            asyncio.run(serve(config(), Speech()))
        except KeyboardInterrupt:
            pass
    elif command == "claude":
        run_claude(args)
    elif command == "hook":
        run_hook()
    elif command == "channel":
        asyncio.run(run_channel())
        os._exit(0)
    else:
        sys.exit(__doc__)


if __name__ == "__main__":
    main()
