"""Makes core/ids_data.h: who made a radio, and what sends which Bluetooth message. Run it now and then for fresh lists:

    python tools/make_ids.py

It downloads public lists into a temporary folder and only reads them:
- the IEEE address lists, by way of the npm package oui-data (BSD-2-Clause)
- company and service numbers from Nordic's bluetooth-numbers-database, and the brand numbers of the Bluetooth SIG
- the devices that Home Assistant finds by Bluetooth (Apache-2.0)
- the models of xiaomi-ble (Apache-2.0) and pySwitchbot (MIT)
"""
import ast, io, json, pathlib, re, sys, tarfile, tempfile, unicodedata, urllib.request, zipfile

RAW = "https://raw.githubusercontent.com/"
HERE = pathlib.Path(__file__).resolve().parent.parent
CACHE = pathlib.Path(sys.argv[1]) if len(sys.argv) > 1 else pathlib.Path(tempfile.mkdtemp())
CACHE.mkdir(exist_ok=True)


def get(name, url):
    path = CACHE / name
    if not path.exists():
        print("getting", name)
        path.write_bytes(urllib.request.urlopen(url, timeout=60).read())
    return path.read_bytes()


def wheel(package, inside):
    meta = json.loads(get(package + ".json", f"https://pypi.org/pypi/{package}/json"))
    url = next(u["url"] for u in meta["urls"] if u["url"].endswith(".whl"))
    return zipfile.ZipFile(io.BytesIO(get(package + ".whl", url))).read(inside).decode()


# ---- Names -----------------------------------------------------------------------------------
LEGAL = (r"(co|company|corp|corporation|inc|incorporated|ltd|limited|gmbh|b\.?v|n\.?v|ag|a/s|as|ab|oy|sas|s\.?a\.?s|sa|s\.?a|s\.?r\.?l|srl|s\.?p\.?a|spa|llc|l\.?l\.?c|plc|kg|"
         r"pte|pty|pvt|private|kft|sp\.? ?z ?o\.?o|d\.?o\.?o|a\.?s|s\.?r\.?o|technologies|technology|technologyco|international|holdings?|electronics|the)")


def tidy(name):
    s = unicodedata.normalize("NFKD", name.replace("ß", "ss").replace("ø", "o").replace("Ø", "O").replace("æ", "ae"))
    s = "".join(c for c in s if 32 <= ord(c) < 127)
    s = re.sub(r"\((shenzhen|shanghai|china|singapore|beijing|suzhou|hangzhou|shen ?zhen|xiamen|guangzhou|trading|jiangsu|tianjin|hong ?kong|hk)[^)]*\)", " ", s, flags=re.I)
    s = re.sub(r"\(formerly[^)]*\)?.*", "", s, flags=re.I)
    s = re.sub(r"\s+", " ", s.replace('"', "")).strip(" ,.;-")
    s = re.sub(r"^(shen ?zhen|hangzhou|zhejiang|beijing|shanghai|guangdong|guangzhou|dongguan|suzhou|xiamen|chengdu|ningbo|nanjing|wuhan|fujian|jiangsu|anhui) (city )?(?=\w{3})", "", s, flags=re.I)
    while True:
        t = re.sub(r"[\s,.&]+" + LEGAL + r"\.?$", "", s, flags=re.I).strip(" ,.;&-")
        if t == s or len(t) < 2:
            break
        s = t
    s = " ".join(w.capitalize() if w.isupper() and len(w) > 5 and w.isalpha() else w for w in s.split(" "))
    return s[:34].strip(" ,.;&-(") or "Unknown"


# What a maker is known for: the kind (Spot) and a sentence for the page.
HINTS = [
    ("Camera", "Makes security cameras", r"hikvision|ezviz|dahua (technology|zhilian)|reolink|arlo tech|axis communications|blink by amazon|hanwha vision|uniview tech|tiandy|lorex tech|amcrest|swann comm|vivotek|mobotix|instar deutsch|foscam|wyze labs|xiaoyi|bosch security"),
    ("Camera", "Makes video doorbells and cameras", r"^ring llc"),
    ("Camera", "Makes hand cameras, by DJI", r"dji osmo|dji ronin"),
    ("Drone", "Makes drones", r"sz dji|dji baiwang|^parrot sa|skydio|yuneec|^autel (robotics|lntell)"),
    ("SmartHome", "Philips Hue lights and bridges", r"signify|philips lighting"),
    ("SmartHome", "Smart plugs, lamps and sensors, sold under many names", r"tuya smart"),
    ("SmartHome", "Smart relays, plugs and meters", r"allterco|shelly europe"),
    ("SmartHome", "A chip in many smart home devices and home-made ones", r"^espressif"),
    ("SmartHome", "Energy meters and plugs, a Dutch make", r"homewizard"),
    ("SmartHome", "Homey, a Dutch smart home hub", r"^athom b"),
    ("SmartHome", "Thermostats and plugs, a Dutch make", r"plugwise"),
    ("SmartHome", "Smart locks", r"^nuki home|assa abloy|^assa$"),
    ("SmartHome", "Thermostats and radiator valves", r"^tado|eq-3|^resideo|honeywell environ"),
    ("SmartHome", "Weather stations, thermostats and cameras", r"^netatmo"),
    ("SmartHome", "Google Nest: thermostats, cameras, doorbells", r"^nest labs"),
    ("SmartHome", "IKEA smart home", r"^ikea of"),
    ("SmartHome", "Aqara sensors and hubs", r"lumi united"),
    ("SmartHome", "Infrared bridges and smart plugs", r"broadlink"),
    ("SmartHome", "Smart plugs and switches", r"meross|^itead"),
    ("SmartHome", "Smart lights", r"^ledvance|^osram gmbh|^nanoleaf|yeelight"),
    ("SmartHome", "Blinds, shutters and roof windows", r"^somfy|^velux|hunter douglas"),
    ("SmartHome", "Heating or air conditioning", r"^daikin|^vaillant|remeha|intergas|mitsubishi electric air|itho daalderop"),
    ("SmartHome", "Alarm systems", r"^ajax systems"),
    ("SmartHome", "House automation", r"^loxone|crestron|control4"),
    ("SmartHome", "Scales, watches and health meters", r"^withings"),
    ("SmartHome", "Robot vacuum cleaners", r"roborock|^dreame|ecovacs|^irobot"),
    ("SmartHome", "Kitchen and washing machines", r"^miele|^bsh "),
    ("SmartHome", "Vacuum cleaners and fans", r"^dyson lim"),
    ("SmartHome", "Solar power", r"^enphase|^solaredge|growatt|^goodwe|^sma solar|victron"),
    ("SmartHome", "Chargers for electric cars", r"^zaptec|^alfen|^myenergi|^easee|wallbox char|chargepoint"),
    ("SmartHome", "Speakers", r"^sonos,? |^sonos co"),
    ("SmartHome", "Echo, Fire TV or Kindle", r"^amazon tech|^amazon\.com"),
    ("SmartHome", "TV or streaming box", r"^roku|tpvision|^tpv (audio|display)|^vizio"),
    ("Bluetooth", "Pixel phones, Chromecast, Nest speakers and Wi-Fi", r"^google"),
    ("Bluetooth", "iPhone, iPad, Mac, Watch, TV or HomePod", r"^apple,? "),
    ("Bluetooth", "FRITZ!Box routers", r"^avm "),
    ("Bluetooth", "Routers and access points", r"^ubiquiti|^zyxel|^sagemcom|^arris|^commscope|^vantiva|^technicolor|^sercomm|compal broad|^kpn|^netgear|^linksys|routerboard|mikrotik|^aruba|^ruckus|^cisco|^asustek|^tp-link"),
    ("Bluetooth", "Game consoles", r"^nintendo|sony interactive"),
    ("Bluetooth", "Small computers for makers", r"^raspberry pi"),
    ("Bluetooth", "Quest headsets and glasses", r"^meta platforms|^oculus"),
    ("Bluetooth", "Cars", r"^tesla,? ?inc|^harman/becker|continental automotive|^bayerische motoren|^volkswagen|^volvo car"),
    ("Bluetooth", "Sports watches and trackers", r"^garmin|^fitbit|^polar electro|^suunto|huami|^wahoo"),
    ("Bluetooth", "Headphones and speakers", r"^bose corp|^gn (netcom|audio)|sennheiser|^harman intern|bang & olufsen|jabra"),
    ("Bluetooth", "Printers and scanners", r"^canon|seiko epson|^brother ind|^kyocera"),
    ("Bluetooth", "Computers", r"^intel corp|^dell|^hp inc|hewlett|^lenovo|^micro-star|^microsoft"),
]

names, order = {}, []


def name(raw, hint=None):
    """The number of a name. The same name with another hint is another one."""
    if hint is None:
        hint = next((i + 1 for i, h in enumerate(HINTS) if re.search(h[2], raw, re.I)), 0)
    key = (tidy(raw), hint)
    if key not in names:
        names[key] = len(order)
        order.append(key)
    return names[key]


def c(text):
    return '"' + text.replace("\\", "\\\\").replace('"', '\\"') + '"'


# ---- Addresses -------------------------------------------------------------------------------
npm = json.loads(get("oui-meta.json", "https://registry.npmjs.org/oui-data/latest"))
tar = tarfile.open(fileobj=io.BytesIO(get("oui.tgz", npm["dist"]["tarball"])))
oui = json.load(tar.extractfile("package/index.json"))
prefixes = {k.replace(":", "").upper(): name(v.split("\n")[0]) for k, v in oui.items() if v.split("\n")[0].lower() != "private"}

# ---- Bluetooth numbers -----------------------------------------------------------------------
NORDIC = RAW + "NordicSemiconductor/bluetooth-numbers-database/master/v1/"
companies = {x["code"]: name(x["name"]) for x in json.loads(get("company_ids.json", NORDIC + "company_ids.json"))}
services, long = {}, {}
for number, who in re.findall(r"- uuid: 0x([0-9A-F]{4})\s+name: '?(.*?)'?\n", get("sig_member_uuids.yaml",
        "https://bitbucket.org/bluetooth-SIG/public/raw/main/assigned_numbers/uuids/member_uuids.yaml").decode()):
    services[int(number, 16)] = name(who)
for x in json.loads(get("service_uuids.json", NORDIC + "service_uuids.json")):
    u = x["uuid"].replace("-", "")
    if len(u) == 4:
        services.setdefault(int(u, 16), name(x["name"], 0)) if int(u, 16) >= 0xFC00 else services.update({int(u, 16): name(x["name"], 0)})
    elif len(u) == 32:
        long[u.upper()] = name(x["name"], 0)
looks = {}
for x in json.loads(get("gap_appearance.json", NORDIC + "gap_appearance.json")):
    looks[x["category"] << 6] = name(x["name"], 0)
    for s in x.get("subcategory", []):
        looks[x["category"] << 6 | s["value"]] = name(s["name"], 0)

# ---- Devices ---------------------------------------------------------------------------------
BASE = "-0000-1000-8000-00805f9b34fb"
SKIP = {"ibeacon", "homekit_controller", "bthome", "kegtron"}  # read in spotter.cpp, or too vague
PLAIN = {"specialized_turbo": "Specialized e-bike", "steamvr_base_station": "SteamVR base station"}
LABEL = {"improv_ble": "Waits for Wi-Fi settings (Improv)", "led_ble": "LED strip", "ld2410_ble": "LD2410 presence sensor", "iron_os": "Soldering iron (IronOS)", "besen": "Besen car charger",
         "exicom_spin_ble": "Spin car charger", "acaia": "Acaia coffee scale", "oralb": "Oral-B toothbrush", "husqvarna_automower_ble": "Husqvarna robot mower", "gardena_bluetooth": "Gardena watering",
         "eufylife_ble": "eufy scale", "okok_scale": "OKOK scale", "lamarzocco": "La Marzocco coffee machine", "idasen_desk": "IKEA Idasen desk", "yalexs_ble": "Yale or August lock", "flic_button": "Flic button",
         "tilt_ble": "Tilt hydrometer", "eq3btsmart": "eQ-3 radiator valve", "eurotronic_cometblue": "Comet Blue radiator valve", "fjaraskupan": "Fjaraskupan cooker hood", "hue_ble": "Philips Hue light"}
source = get("ha_bt.py", RAW + "home-assistant/core/dev/homeassistant/generated/bluetooth.py").decode()
found = ast.literal_eval(source[source.index("= [") + 2:])
nice = {}


def walk(d):
    for k, v in d.items():
        if isinstance(v, dict):
            if v.get("name"):
                nice[k] = v["name"]
            walk(v.get("integrations", {}))


walk(json.loads(get("ha_integrations.json", RAW + "home-assistant/core/dev/homeassistant/generated/integrations.json"))["integration"])
rules = []


def rule(label, kind="SmartHome", company=-1, start=b"", service="", data="", pattern=""):
    def split(u):
        u = u.lower()
        if u.endswith(BASE) and u.startswith("0000"):
            return int(u[4:8], 16), ""
        return -1, u.replace("-", "").upper()
    short, full = split(service) if service else (-1, "")
    with_data = split(data)[0] if data else -1
    assert not (data and with_data < 0) and len(start) <= 12
    rules.append((label, kind, company, start, short, full, with_data, pattern))


for x in found:
    d = x["domain"]
    if d in SKIP or (x.get("manufacturer_id") == 0x59 and "manufacturer_data_start" not in x and "service_uuid" not in x):
        continue
    label = LABEL.get(d) or PLAIN.get(d) or re.sub(r" (BLE|Bluetooth)$", "", nice.get(d, d))
    if "service_data_uuid" in x and not x["service_data_uuid"].lower().endswith(BASE):
        x["service_uuid"] = x.pop("service_data_uuid")
    rule(label, "Bluetooth" if d in PLAIN else "SmartHome", x.get("manufacturer_id", -1), bytes(x.get("manufacturer_data_start", [])), x.get("service_uuid", ""), x.get("service_data_uuid", ""), x.get("local_name", ""))

for label, kind, more in [
    ("Tesla car", "Bluetooth", {"pattern": "S" + "[0-9a-f]" * 16 + "C"}),
    ("Meshtastic radio", "Bluetooth", {"service": "6ba1b218-15a8-461f-9fa8-5dcae273eafd"}),
    ("MeshCore radio", "Bluetooth", {"pattern": "MeshCore-*"}),
    ("Samsung TV", "SmartHome", {"pattern": "[[]TV] *"}),
    ("LG TV", "SmartHome", {"pattern": "[[]LG] webOS*"}),
    ("HomeWizard", "SmartHome", {"pattern": "HWE-*"}),
    ("Ready to pair (Fast Pair)", "Bluetooth", {"service": "0000fe2c" + BASE}),
    ("Phone with corona warnings", "Bluetooth", {"service": "0000fd6f" + BASE}),
    ("Matter device, not set up yet", "SmartHome", {"service": "0000fff6" + BASE}),
    ("Xiaomi or Mijia device", "SmartHome", {"data": "0000fe95" + BASE}),
    ("Philips Hue", "SmartHome", {"service": "0000fe0f" + BASE}),
    ("Sonos speaker", "SmartHome", {"service": "0000fe07" + BASE}),
    ("Nordic UART, often home-made", "Bluetooth", {"service": "6e400001-b5a3-f393-e0a9-e50e24dcca9e"}),
]:
    rule(label, kind, **more)

xiaomi = {int(a, 16): f"{n} {m}".replace("Temperature/Humidity", "Climate") for a, n, m in re.findall(r'0x([0-9A-F]{4}): DeviceEntry\(\s*name="([^"]*)",\s*model="([^"]*)"', wheel("xiaomi-ble", "xiaomi_ble/devices.py"))}
switchbot = {}
for key, label in re.findall(r'\n    (b?"[^"]+"): \{.*?"modelFriendlyName": "([^"]+)"', wheel("PySwitchbot", "switchbot/adv_parser.py"), re.S):
    value = ast.literal_eval(key)
    if len(value) == 1:
        switchbot.setdefault(value[0] if isinstance(value, bytes) else ord(value), label)

# ---- Write -----------------------------------------------------------------------------------
out = [f"""// Made by tools/make_ids.py, do not change by hand. Sources and licences are in that file and in the README.
#pragma once
#include <cstdint>

struct IdHint {{ Spot kind; const char* says; }};
struct IdRule {{ const char* label; Spot kind; int32_t company; uint8_t startSize; uint8_t start[12]; int32_t service; const char* full; int32_t withData; const char* pattern; }};
struct IdText {{ uint16_t id; const char* text; }};
"""]


def numbers(kind, title, values, fmt="{}"):
    out.append(f"static const {kind} {title}[] = {{")
    line = ""
    for v in values:
        part = fmt.format(v) + ","
        if len(line) + len(part) > 150:
            out.append(line)
            line = ""
        line += part
    out.extend([line, "};"])


out.append("static const IdHint kHints[] = {{Spot::Bluetooth, \"\"},")
out.extend(f"  {{Spot::{k}, {c(t)}}}," for k, t, _ in HINTS)
out.append("};")
at, places = 0, []
for text, _ in order:
    places.append(at)
    at += len(text) + 1
out.append("// All names behind each other, each with a zero at the end.\nstatic const char kNames[] =")
for i in range(0, len(order), 6):
    out.append("  " + " ".join('"' + n.replace("\\", "\\\\").replace('"', '\\"').replace("?", "\\?") + '\\0"' for n, _ in order[i:i + 6]))
out.append(";")
assert len(order) < 65536
out.append("static constexpr int kNameStep = 32;  // of every so many names it says where they begin")
numbers("uint32_t", "kNameAt", places[::32])
numbers("uint8_t", "kNameHint", [h for _, h in order])
for digits in (6, 7, 9):
    keys = sorted(k for k in prefixes if len(k) == digits)
    if digits == 6:
        numbers("uint8_t", "kMaker24", [int(k[i:i + 2], 16) for k in keys for i in (0, 2, 4)])
    elif digits == 7:
        numbers("uint32_t", "kMaker28", [int(k, 16) for k in keys])
    else:
        numbers("uint64_t", "kMaker36", [int(k, 16) for k in keys])
    numbers("uint16_t", f"kMaker{digits * 4}Name", [prefixes[k] for k in keys])
for title, table in (("kCompany", companies), ("kService", services), ("kLook", looks)):
    numbers("uint16_t", title, sorted(table))
    numbers("uint16_t", title + "Name", [table[k] for k in sorted(table)])
numbers("uint8_t", "kLong", [b for k in sorted(long) for b in bytes.fromhex(k)])
numbers("uint16_t", "kLongName", [long[k] for k in sorted(long)])
out.append("static const IdRule kRules[] = {")
for label, kind, company, start, short, full, with_data, pattern in rules:
    out.append(f"  {{{c(label)}, Spot::{kind}, {company}, {len(start)}, {{{','.join(map(str, start))}}}, {short}, {c(full)}, {with_data}, {c(pattern)}}},")
out.append("};")
for title, table in (("kXiaomi", xiaomi), ("kSwitchBot", switchbot)):
    out.append(f"static const IdText {title}[] = {{" + " ".join(f"{{{k}, {c(v)}}}," for k, v in sorted(table.items())) + "};")
(HERE / "core/ids_data.h").write_text("\n".join(out) + "\n")
print(len(prefixes), "addresses,", len(companies), "companies,", len(services) + len(long), "services,", len(rules), "rules,", len(xiaomi), "Xiaomi,", len(switchbot), "SwitchBot,", len(order), "names of", at, "bytes")
for i, h in enumerate(HINTS):
    n = [t for t, x in order if x == i + 1]
    print(f"{h[0]:9} {h[1]}: {len(n)} {n[:9]}")
