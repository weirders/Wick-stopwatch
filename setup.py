#!/usr/bin/env python3
"""Puts the firmware and your settings on the StopWatch, over USB or Wi-Fi.

    pip install "esptool>=5" pyserial
    python setup.py update       # new firmware over Wi-Fi, from the newest stopwatch-remote.zip in your downloads
    python setup.py flash        # firmware over USB, keeps your settings and the Tailscale login
    python setup.py settings     # sends settings.toml to the watch
    python setup.py recording    # saves what you last said to Hermes as recording.wav, to listen to it
    python setup.py log          # saves what the Nearby page found as nearby-log.csv
    python setup.py touch        # saves your last touches as touch.txt, to find out why a gesture went wrong
"""
import argparse, base64, hashlib, hmac, json, os, pathlib, secrets, select, socket, subprocess, sys, time, wave, zipfile, zlib

try:
    import tomllib
except ImportError:
    sys.exit("This needs Python 3.11 or newer.")

HERE = pathlib.Path(__file__).resolve().parent
PARTS = {"0x0": "bootloader.bin", "0x8000": "partition-table.bin", "0x19000": "ota_data_initial.bin",
         "0x20000": "stopwatch-remote.bin"}
APP = "stopwatch-remote.bin"
UPDATE_PORT = 8471
# The key that lets this PC, and nobody else, replace the firmware over Wi-Fi. And where the watch was found the last time.
PAIRING = pathlib.Path.home() / ".stopwatch-remote.json"


def find_port():
    from serial.tools import list_ports
    ports = [p.device for p in list_ports.comports() if p.vid == 0x303A]  # Espressif
    if len(ports) != 1:
        sys.exit(f"Found {len(ports)} matching USB devices. Connect the StopWatch, or name the port with --port.")
    return ports[0]


def flash(port):
    if missing := [n for n in PARTS.values() if not (HERE / "firmware" / n).is_file()]:
        sys.exit(f"The folder firmware has no {missing[0]}. Take stopwatch-remote.zip from the releases on GitHub, or build it: see guide/developing.md")
    cmd = [sys.executable, "-m", "esptool", "--chip", "esp32s3", "--port", port, "write-flash"]
    for offset, name in PARTS.items():
        cmd += [offset, str(HERE / "firmware" / name)]
    if code := subprocess.call(cmd):
        sys.exit(code)
    print("\nThe firmware is on the watch. Now the key for updates over Wi-Fi...")
    try:
        pair(port)
    except (Exception, SystemExit) as e:  # the port can be gone for a moment
        sys.exit(f"The firmware is fine, but the watch did not take the key: {e}\nTry again with: python setup.py pair")


class Watch:
    def __init__(self, port):
        import serial
        self.s = serial.Serial()
        self.s.port, self.s.baudrate, self.s.timeout = port, 115200, 1
        self.s.dtr = self.s.rts = False  # do not reset the watch
        self.s.open()
        for _ in range(10):
            self.send("\nSETUP?")
            if self.wait_for(("SETUP READY",), 2):
                return
        sys.exit("The watch does not answer. Is the firmware on it, and is the screen on?")

    def send(self, line):
        self.s.write(line.encode() + b"\n")

    def wait_for(self, prefixes, seconds):
        end = time.time() + seconds
        while time.time() < end:
            got = self.s.readline().decode("utf8", "replace").strip()
            if got.startswith(prefixes):
                return got
        return ""


def send_settings(port, path):
    if not path.exists():
        sys.exit(f"{path.name} does not exist yet. Copy settings.example.toml to {path.name} and fill it in.")
    config = tomllib.loads(path.read_text(encoding="utf8"))
    if "..." in json.dumps(config):
        sys.exit(f'{path.name} still has "..." in it. Fill in or remove those lines.')
    watch = Watch(port)
    watch.send("SETUP " + json.dumps(config, separators=(",", ":"), ensure_ascii=False))
    answer = watch.wait_for(("SETUP OK", "SETUP ERROR"), 10)
    sys.exit(None if answer == "SETUP OK" else answer or "The watch did not confirm the settings.")


def save_recording(port, path):
    watch = Watch(port)
    watch.send("SOUND?")
    head = watch.wait_for(("SOUND SIZE",), 5)
    if not head:
        sys.exit("The watch does not know this command yet. Run setup.py flash first.")
    if head == "SOUND SIZE 0":
        sys.exit("There is no recording. Say something to Hermes first. It is forgotten when the watch restarts or sleeps fully.")
    sound = b""
    while line := watch.wait_for(("SOUND ",), 5):
        if line.startswith("SOUND END "):
            break
        sound += base64.b64decode(line[6:])
    if not line or len(sound) != int(head.split()[2]) or zlib.crc32(sound) != int(line.split()[2]):
        sys.exit("The recording did not come through completely. Try again.")
    with wave.open(str(path), "wb") as w:
        w.setparams((1, 2, 16000, 0, "NONE", ""))
        w.writeframes(sound)
    print(f"Saved {len(sound) / 32000:.1f} seconds in {path}")


def save_log(port, path):
    watch = Watch(port)
    watch.send("LOG?")
    head = watch.wait_for(("LOG SIZE",), 30)  # a full log takes a while to count
    if not head:
        sys.exit("The watch does not know this command yet. Run setup.py flash first.")
    size, data, shown = int(head.split()[2]), bytearray(), -1
    while line := watch.wait_for(("LOG ",), 10):
        if line.startswith("LOG END "):
            break
        data += base64.b64decode(line[4:])
        if (part := len(data) * 100 // max(size, 1)) != shown:
            shown = part
            print(f"\r{part}%", end="", flush=True)
    print()
    if not size:
        sys.exit("The log could not be read.")
    if not line or len(data) != size or zlib.crc32(data) != int(line.split()[2]):
        sys.exit("The log did not come through completely. Try again.")
    path.write_bytes(data)
    lines = data.count(b"\n") - 1
    print(f"Saved {lines} sightings in {path}")


def save_touches(port, path):
    watch = Watch(port)
    watch.send("TOUCH?")
    lines = []
    while line := watch.wait_for(("TOUCH ",), 5):
        if line.startswith("TOUCH END "):
            break
        lines.append(line[6:])
    if not line:
        sys.exit("The touches did not come through completely. Run setup.py flash first if you did not do that yet, or try again.")
    if len(lines) != int(line.split()[2]):
        sys.exit("Some touches got lost on the way. Try again.")
    if not lines:
        sys.exit("There are no touches yet. Tap and swipe on the watch first. They are forgotten when it restarts or sleeps fully.")
    path.write_text("\n".join(lines) + "\n", encoding="utf8")
    print(f"Saved {len(lines)} lines in {path}")


# ---- Updates over Wi-Fi. The other side is core/updater.cpp ---------------------------------------


def load_pairing():
    try:
        saved = json.loads(PAIRING.read_text(encoding="utf8"))
        return saved if len(bytes.fromhex(saved["key"])) == 32 else {}
    except (OSError, ValueError, KeyError, TypeError):
        return {}


def save_pairing(saved):
    fd = os.open(PAIRING, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with open(fd, "w", encoding="utf8") as f:
        json.dump(saved, f)


def pair(port):
    saved = load_pairing() or {"key": secrets.token_hex(32), "hosts": []}
    import serial
    for attempt in range(8):  # the watch has just restarted
        try:
            watch = Watch(port)
            break
        except serial.SerialException as e:
            if attempt == 7:
                sys.exit(str(e))
            time.sleep(1.5)
    watch.send("UPDATEKEY " + saved["key"])
    if watch.wait_for(("UPDATEKEY OK", "UPDATEKEY ERROR"), 5) != "UPDATEKEY OK":
        sys.exit("The watch does not know this command yet. Run setup.py flash first.")
    watch.s.close()
    save_pairing(saved)
    print("The watch has the key. Looking for it on the network, to see if that works too...")
    if w := find_watch(saved, 60):
        w.hello()
        print(f"Found it at {w.host}. From now on you do not need the cable: python setup.py update")
    else:
        print("I do not see it on the network yet. That can be a watch that is still connecting. The next update will try again.")


class WifiWatch:
    """One connection to the watch. It says who it is first."""

    def __init__(self, host, key, timeout=4):
        self.host, self.key, self.rest = host, bytes.fromhex(key), b""
        self.s = socket.create_connection((host, UPDATE_PORT), timeout)
        self.s.settimeout(30)
        words = self.line().split()
        if len(words) != 5 or words[:2] != ["STOPWATCH", "1"]:
            raise OSError("that is not the watch")
        self.nonce, self.build, self.tailnet = words[2:]

    def line(self):
        while b"\n" not in self.rest:
            got = self.s.recv(4096)
            if not got:
                raise ConnectionError("the watch closed the connection")
            self.rest += got
        one, self.rest = self.rest.split(b"\n", 1)
        return one.decode("utf8", "replace")

    def ask(self, what, *words):
        signed = " ".join([what, self.nonce, *words]).encode()
        mac = hmac.new(self.key, signed, hashlib.sha256).hexdigest()
        self.s.sendall((" ".join([what, *words, mac]) + "\n").encode())
        answer = self.line()
        if answer != "OK":
            self.s.close()
            if answer == "NO wrong key":
                sys.exit("The watch has the key of another PC. Connect it over USB once and run: python setup.py pair")
            sys.exit("The watch says no: " + answer.removeprefix("NO "))

    def hello(self):
        self.ask("HELLO")
        self.s.close()

    def send(self, data):
        self.ask("UPDATE", str(len(data)), hashlib.sha256(data).hexdigest())
        at, shown = 0, -1
        while True:
            can_read, can_write, _ = select.select([self.s], [self.s] if at < len(data) else [], [], 60)
            if not can_read and not can_write:
                raise ConnectionError("the watch does not answer any more")
            if can_write:
                at += self.s.send(data[at:at + 16384])
            while can_read or b"\n" in self.rest:
                can_read = False
                line = self.line()
                if line == "DONE":
                    print("\r100%")
                    return
                if line.startswith("NO "):
                    print()
                    sys.exit("The update stopped: " + line[3:] + ". The watch still has the old version.")
                if line.startswith("AT ") and int(line[3:]) != shown:
                    shown = int(line[3:])
                    print(f"\r{shown}%", end="", flush=True)


def call_out(seconds=0.6):
    """Asks on every network of this PC where the watch is."""
    mine = {"0.0.0.0"}
    try:
        mine |= {a[4][0] for a in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET)}
    except OSError:
        pass
    sockets = []
    for address in mine:
        s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        try:
            s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
            s.bind((address, 0))
            s.sendto(b"STOPWATCH?", ("255.255.255.255", UPDATE_PORT))
            sockets.append(s)
        except OSError:
            s.close()
    found, end = [], time.time() + seconds
    while sockets and (left := end - time.time()) > 0:
        for s in select.select(sockets, [], [], left)[0]:
            try:
                data, (host, _) = s.recvfrom(64)
            except OSError:
                continue
            if data == b"STOPWATCH!" and host not in found:
                found.append(host)
    for s in sockets:
        s.close()
    return found


def tailnet_name():
    try:
        return tomllib.loads((HERE / "settings.toml").read_text(encoding="utf8")).get("tailscale_name", "stopwatch")
    except (OSError, ValueError):
        return "stopwatch"


def find_watch(saved, seconds, host=None):
    end, told = time.time() + seconds, False
    while True:
        places = [host] if host else [*call_out(), *saved.get("hosts", []), tailnet_name()]
        for place in dict.fromkeys(places):  # each once
            try:
                w = WifiWatch(place, saved["key"])
            except OSError:
                continue
            hosts = [w.s.getpeername()[0]] + ([w.tailnet] if w.tailnet != "-" else [])
            if not host and hosts != saved.get("hosts"):
                save_pairing({**saved, "hosts": list(dict.fromkeys(hosts))})
                saved["hosts"] = hosts
            return w
        if time.time() > end:
            return None
        if not told and seconds:
            told = True
            print("I do not see the watch yet. Wake it with the red button, and leave the pages PC remote and Nearby. I keep looking...")
        time.sleep(1)


def newest_zip():
    found = [f for d in dict.fromkeys((HERE, *list(HERE.parents)[:2], pathlib.Path.home() / "Downloads")) if d.is_dir()
             for f in d.glob("stopwatch-remote*.zip") if f.is_file()]
    return max(found, key=lambda f: f.stat().st_mtime, default=None)


def open_zip(path):
    """The files of a download, by their name inside the folder."""
    files = {}
    with zipfile.ZipFile(path) as z:
        for info in z.infolist():
            parts = pathlib.PurePosixPath(info.filename.replace("\\", "/")).parts
            if info.is_dir() or len(parts) < 2:
                continue
            if parts[0] != "stopwatch-remote" or ".." in parts or any(":" in p for p in parts):
                sys.exit(f"{path.name} is not a download of the watch.")
            files[parts[1:]] = z.read(info)
    if ("firmware", APP) not in files:
        sys.exit(f"There is no firmware in {path.name}.")
    return files


def describe(app):
    """The build and the date inside a firmware file."""
    if len(app) < 0x100 or app[0] != 0xE9 or app[32:36] != bytes.fromhex("3254cdab") or app[80:112].rstrip(b"\0") != b"stopwatch-remote":
        sys.exit("That is no firmware for the watch.")
    text = lambda a, b: app[a:b].split(b"\0")[0].decode("ascii", "replace")
    return app[176:184].hex(), f"{text(128, 144)} {text(112, 128)[:5]}"


def update(path, host):
    saved = load_pairing()
    if not saved:
        sys.exit("This PC and the watch do not know each other yet. Connect the watch over USB once and run: python setup.py flash")
    path = path or newest_zip()
    files = {}
    if path and path.suffix.lower() == ".zip":
        files = open_zip(path)
        app = files[("firmware", APP)]
    else:
        path = path or HERE / "firmware" / APP
        app = path.read_bytes()
    build, date = describe(app)
    print(f"New version: {date}, from {path}")
    w = find_watch(saved, 120, host)
    if not w:
        sys.exit("The watch cannot be found. It has to be awake, and on the same Wi-Fi as this PC or on Tailscale. The cable always works: python setup.py flash")
    if w.build == build:
        w.s.close()
        print("The watch already has this version.")
    else:
        print(f"Sending it to the watch at {w.host}. That takes a minute or so.")
        try:
            w.send(app)
        except OSError as e:
            sys.exit(f"\nThe connection was lost ({e}). The watch still has the old version. Try again.")
        w.s.close()
        print("The watch restarts...")
        check_update(saved, build, host)
    for parts, data in files.items():  # this folder gets the new version too. Your own files are not in a download
        to = HERE.joinpath(*parts)
        if parts[-1] != "settings.toml" and not (to.exists() and to.read_bytes() == data):
            to.parent.mkdir(parents=True, exist_ok=True)
            to.write_bytes(data)
    if files:
        print("This folder is up to date too.")


def check_update(saved, build, host):
    time.sleep(6)
    end, old = time.time() + 100, 0
    while time.time() < end:
        w = find_watch(saved, 0, host)
        if w:
            w.s.close()
            if w.build == build:
                return print("Done. The watch runs the new version.")
            old += 1
            if old > 2:
                sys.exit("The watch runs the old version again, because the new one did not start well.")
        time.sleep(2)
    print("The watch has the new version, but I do not see it on the network yet. Its screen tells how it went.")


p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
p.add_argument("action", choices=["update", "flash", "pair", "settings", "recording", "log", "touch"])
p.add_argument("--port", help="for example COM5 or /dev/ttyACM0")
p.add_argument("--file", type=pathlib.Path, default=HERE / "settings.toml")
p.add_argument("--from", dest="source", type=pathlib.Path, help="update: this zip or .bin instead of the newest download")
p.add_argument("--host", help="update: the address of the watch, when it is not found by itself")
a = p.parse_args()
if a.action == "update":
    update(a.source, a.host)
    sys.exit()
port = a.port or find_port()
if a.action == "pair":
    pair(port)
elif a.action == "flash":
    flash(port)
elif a.action == "settings":
    send_settings(port, a.file)
elif a.action == "recording":
    save_recording(port, HERE / "recording.wav")
elif a.action == "log":
    save_log(port, HERE / "nearby-log.csv")
else:
    save_touches(port, HERE / "touch.txt")
