# Using it

[The buttons](#the-buttons) · [The menu](#the-menu) · [The red button](#the-red-button) · [When someone sets off](#when-someone-sets-off) · [The doorbell](#the-doorbell) · [An appointment in your calendar](#an-appointment-in-your-calendar) · [The alarm clock](#the-alarm-clock) · [The stopwatch](#the-stopwatch) · [The timers](#the-timers) · [The PC remote](#the-pc-remote) · [The knife angle](#the-knife-angle) · [The spirit level](#the-spirit-level) · [The vibration meter](#the-vibration-meter) · [Nearby](#nearby) · [Network](#network) · [Signal safari](#signal-safari) · [The log of Nearby](#the-log-of-nearby) · [The calendar](#the-calendar) · [Wick follows your day](#wick-follows-your-day) · [Wick](#wick) · [When it understands you badly](#when-it-understands-you-badly) · [When touch does something else than you meant](#when-touch-does-something-else-than-you-meant) · [The settings on the watch](#the-settings-on-the-watch) · [Other Wi-Fi networks](#other-wi-fi-networks)

Controlling it from a phone or laptop: [the web app](web-app.md).

## The buttons

| | Click | Hold |
|---|---|---|
| Left button | Next item, person or chat | Talk to the open chat, let go to read it back |
| Right button | Next page | Switch the selected item |
| Both side buttons | Nothing | After 3 seconds: open or close the map |
| Left button, on the stopwatch | Start and stop | Talk, as everywhere |
| Right button, on the stopwatch | Next page | Lap while it runs, reset when it stands still |
| Left button, timers | New timer. With a timer open: start and pause | With a timer open: record a message. Otherwise talk |
| Right button, timers | Back to the list, then next page | Reset the open timer |
| Left button, alarm clock | New alarm. With an alarm open: done | With an alarm open: record a message. Otherwise talk |
| Any button, while an alarm rings | Snooze, 9 minutes | Snooze, 9 minutes |
| Left button, in the menu | Next icon | Nothing |
| Right button, in the menu | Close the menu | Open the chosen page |
| Left button, PC remote | Start presenting | Talk, as everywhere |
| Right button, PC remote | Next page | Mute |
| Left button, while presenting | Slide back | Slide back |
| Right button, while presenting | Next slide | Stop presenting |
| Left button, knife angle | Zero | Zero again while it measures, otherwise talk |
| Right button, knife angle | Next page | Back to choosing the angle |
| Left button, level | Compare with how it lies now, and back | Talk, as everywhere |
| Left button, vibration | Keep the number to compare with, and forget it | Talk, as everywhere |
| Left button, Nearby | Start. While it looks: radar or list, or walk to what is open | Talk, as everywhere |
| Left button, Network | Scan, or stop. With a device open: scan its ports | Talk, as everywhere |
| Right button, Nearby | One step back, then next page | Stop looking |

Holding the left button always talks to the chat that is open on the Agents page. From another page the watch goes to the chat
that was open last. The name of the agent and the chat is on the screen while you talk and while you read it back.

After you talk, the watch shows what it heard. The left button or Send sends it, the right button or Cancel throws it away,
and holding the left button again records it anew. When an agent asks for permission, the watch buzzes and lights up. Tap
Allow or Deny, or press the right button to decide later. You can still answer on the computer, the first answer counts.

Hermes shows its six latest chats and "New chat". A Telegram group has its own name there, a private chat has the title that
Hermes gave it. When you answer in a Telegram chat from the watch, the reply also appears in Telegram. Your own message does
not, because a bot cannot post in your name. A permission question can be answered on the watch or in Telegram.

## The menu

Swipe up from the bottom edge, or tap the dots there, for all pages as a ring of icons. Tap one to go there. To close the menu, swipe down
or click the right button. With *Edit*, tap an icon to hide that page or show it again, and drag an icon along the ring to put it somewhere else. Holding an icon
also starts moving it. A hidden page is only skipped while you swipe: you still open it from the menu. The clock always is the first page. The map is not
in the ring: hold both side buttons for three seconds to open it.

Swipe sideways for another page. Tap a light to switch it, hold it to dim. The garage door and locks ask for a second tap.

## The red button

It switches the screen off and on, with one press. What you started goes on meanwhile: Nearby, timers and the stopwatch.
On battery full sleep follows after 5 minutes, unless Nearby runs or *Stay awake* is on, see [the settings](#the-settings-on-the-watch). While the screen is dark, touch and the two other buttons
do nothing. Only a question from an agent or somebody who sets off lights the screen by itself, for 30 seconds, and a
timer that runs out or an alarm, until you stop it. The red button stops a timer too, and lets an alarm snooze. Two quick presses
switch the watch off, one press switches it on again. Do not hold the red button: after 2 seconds that is for loading new software.
While you present, the red button does nothing. The green light is on for a few seconds when the watch starts, and off after that.

The map is not one of the pages you swipe through. Hold both side buttons for three seconds to open it. To go back to where you
were, do that again, click the right button, tap the arrow at the top, or swipe in from the left or right edge.

## When someone sets off

When somebody on the map leaves, the watch buzzes twice, lights up and shows who it is. Tap for the map, or press a button to close it.
You get one message per trip: only after at least 200 metres, more when the phone is unsure of its position, and again only after
that person has been in one place for 15 minutes. It depends on how often their phone tells Home Assistant where it is.

- The watch must not tell you that you are moving yourself. Put `ha_me = "person.yourname"` in `settings.toml` for that. You find
  the name in Home Assistant under Settings, People. It is not needed when `ha_token` belongs to your own account.
- On battery the watch sleeps fully after 5 minutes and cannot hear anything then. Plugged in, or with the switch *On battery*
  on, it always gets the message.
- To turn the messages off, use the switch *Movement* in the settings on the watch.

## The doorbell

Give it the label `stopwatch` in Home Assistant. The watch then buzzes, chimes, lights up and shows it when somebody rings, on every page. It knows a
doorbell by its class (an `event` of the class doorbell), or as a `binary_sensor` with "doorbell" or "deurbel" in its name or id. A ring during dictating or a presentation
waits until that is done, up to a minute. The watch cannot hear the bell in full sleep, without a connection, or while Wi-Fi is off for *Nearby* or *PC remote*. How loud the
chime is goes by the volume in the settings.

## An appointment in your calendar

Ten minutes before it starts the watch buzzes, lights up and shows what it is and where. Tap for the calendar, or press a
button to close it. Tap the top of the calendar page to choose 5, 10, 15 or 30 minutes, or no buzz. You get one message for each appointment, and none for whole
days. While you present or dictate it waits. It also works from full sleep: before the watch falls asleep it keeps the next six appointments. What changes in your
calendar after that, it only sees once it is awake and connected again. While it is awake, it looks for changes every ten minutes.

## The alarm clock

Up to three alarms.

- Tap the plus for a new one. Swipe along the outer edge to set the hour. Tap the minutes to set those. Tap days to repeat it on those days. Without days it
  rings once. The changes count at once, *Done* only goes back to the list. The switch in the list turns an alarm off and on.
- Hold the left button and speak, or tap *Record*, for your own message of up to 8 seconds. Without one you hear a chime.
- It rings and buzzes until you do something. Only *Stop* on the glass stops it. *Snooze* and every button, also the red one, let it ring again after 9 minutes.
  To end a snooze, tap the switch of that alarm. When nobody does anything for 5 minutes, it snoozes by itself, twice, and then gives up until the next time.
- The volume is the one in the settings. **At zero an alarm only buzzes.**
- The clock page shows an alarm within 24 hours, next to the battery.
- It wakes the watch from full sleep. It cannot ring when you switched the watch off with two presses, when the battery is empty, or while the watch is a USB
  drive. When you switch the watch on within half an hour after the time, it still rings. While you present, it waits.

## The stopwatch

It keeps up to 99 laps, with the fastest in green and the slowest in red. It counts from the moment you press, not
from when the screen shows it. It also goes on while the watch sleeps fully. The time of that part is corrected once the watch has
the time from the internet again. While it runs on the screen, the screen stays on for up to 30 minutes.

## The timers

The page opens with a new timer of five minutes.

- Swipe along the outer edge to set it, clockwise for longer. That turns the minutes, once around is an hour. Tap the hours or the
  seconds first to turn those. The longest is a second less than a day.
- To give it a message, hold the left button and speak, or tap *Record*, up to 8 seconds. With the button, speak while the screen says *Recording* and let go after the last
  word: the moments of the press and the release are left out, because the button clicks. You hear it back once. Tap *Redo* for
  another one. Without a message you hear a chime.
- *Start* shows all timers, the one that ends first on top. Tap one to open it, or its right end to pause it. The plus makes
  another, up to five. The clock page shows the first three.
- When a timer runs out, the watch lights up, buzzes and repeats the message until you stop it. Tap *Stop* or press any button.
  *+1 min* lets it run a little longer. After *Stop* the timer stays in the list, ready to be used again. The bin deletes it.
- While you present it stays silent and the screen only says that a timer ran out. It rings when you stop presenting. While you
  dictate it waits too.
- Timers go on when the screen is dark. On battery the watch sleeps fully after 5 minutes. A running timer wakes it a little too
  early, because the clock of a sleeping chip is not exact, and then it counts down the last part. Timers and messages are still
  there after a restart. When the watch is switched off with two presses it cannot ring, and does so when you switch it on.
- Every message is made equally loud, also when you spoke softly or from a distance. The volume is in the settings that you swipe
  down. At zero the watch only buzzes.
- Messages stay on the watch. They are not sent anywhere.

## The PC remote

The watch is a Bluetooth keyboard for your PC, so nothing has to be installed there. The first time:

1. Open the page on the watch and wait for "Add me on your PC".
2. On Windows, open Settings, Bluetooth & devices, Add device, Bluetooth, and choose *Wick StopWatch*.

After that the PC connects by itself when you open the page, and lets go a minute after you leave it. For another PC tap *Other PC?*
or *New PC*. The watch remembers three. Computers it does not know are sent away, unless you ask for a new one. When you removed the
watch from Windows, tap *New PC* before you add it again.

- **Mute** sends Windows + Alt + K, the keys of Windows 11 for the microphone in a call. That only works with apps that support it, such as
  the new Teams. For others put their own keys in `settings.toml`, such as `pc_mute = "alt+a"` for Zoom. Those usually need the
  window of the call to be in front.
- Hold *Softer* or *Louder* to go on.
- **Present**: start the slide show on the PC, then tap *Present* or press the left button. From then on the right button is the next slide
  and the left button is one back. The glass, swipes and messages do nothing. Only holding the right button for more than a second
  stops it, and that does not turn a slide. The screen shows how long you are talking, never goes dark, and the watch does not
  sleep. It buzzes when the connection is lost or a press was not sent.
- It sends the arrow keys, which work in PowerPoint and Google Slides. The window with the slides has to be in front.
- Bluetooth needs about 60 KB of memory to start. If there is too little, or the other connections are not ready within 3 seconds, the watch pauses Wi-Fi and Tailscale until you leave the page. If it still does not start, the page says so.
- If Bluetooth on the watch stops answering for 15 seconds, the page says so and offers to restart the watch. `python setup.py touch` also saves when a PC came and went (the lines that start with `pc-`).

## The knife angle

Choose the angle per side with − and +. 15 degrees is usual for a Japanese kitchen knife, a bit more for a
western one, 20 to 30 for a pocket knife.

1. Dry the blade and stick the back of the watch to its side, near the spine. Nothing may stick out past the edge. Check that the
   magnets hold: some stainless knives and all ceramic ones are not magnetic, and a narrow blade gives too little grip.
2. Lay the blade flat on the stone, press the left button and hold still until the watch buzzes. That is 0 degrees.
3. Raise the spine until the number turns green, and sharpen. The watch buzzes when you drift more than 3 degrees away. It stays
   quiet while the blade lies flat or is off the stone. *Buzz on* switches this off.
4. For the other side, move the watch to the other side of the blade and zero again.

- Keep the watch dry. M5Stack gives no water resistance for it. The glass does nothing while it measures, so drops cannot press
  anything. Take the watch off before you rinse the knife.
- Put the stone level, or keep the knife pointing the same way. The watch compares with gravity, so on a sloping stone a turned
  knife reads wrong by up to the slope. The watch warns when it lay more than 6 degrees from level.
- The blade is a wedge, so its side is not quite its middle. Most kitchen knives make that a difference of 1 to 3 degrees. Use the
  number to do the same every time, not to copy an angle from a book exactly.
- In a simulation with strokes, noise and a sensor that is a little off, it was right to within 1 degree most of the time and 1.7
  at worst. The number itself moves in steps of half a degree. This was not checked with a real knife yet.

## The spirit level

Lay the watch on something, or put its back against a wall or a post. The bubble goes to the high side.
The number turns green within a quarter of a degree, with one short buzz. Under it is the slope in millimetres per metre.

- Calibrate it once: tap *Tap here to calibrate* with the watch flat on a table, wait for the buzz, turn the watch half a turn on the
  same spot, tap *Done* and wait again. The table does not have to be level. The watch remembers it, also without power.
- The left round button (or the left side button) makes how it lies now the zero, to compare two surfaces. Press again for the real level.
- Against a wall it only tells whether the wall leans back or forward, not whether a picture hangs straight: the case is round.
- If the back of the watch does not lie flat, for example on its strap, the number is wrong by as much.

## The vibration meter

Tap the right round button on the same page. Stick or press the watch to the machine: a washing machine, a pump,
a fan. It shows how fast the surface moves back and forth in mm/s, the strongest frequency, and that as turns a minute.

- The words follow the limits for small machines (up to 15 kW) in ISO 10816-1: below 0.7 *Smooth*, below 1.8 *Fine*, below 4.5 *Rough*,
  above that *Too much*. They are meant for the bearings of a motor. Use them as a hint: a washing machine may shake more.
- The left button keeps the number. After cleaning or fixing the machine, the page says how much less or more it is. It stays kept without power.
- It feels 10 to 650 Hz, so nothing slower than 600 turns a minute, and up to 8 g. The case and the strap give way a little, so press it on
  firmly and always at the same spot. In your hand the number means nothing.
- In a simulation the frequency was right to within 0.2 Hz and the strength to within 6%. This was not checked on a real machine yet.

The screen stays on while this page is open. The red button switches it off as always.

## Nearby

Tap *Start*. The watch then listens to Bluetooth and Wi-Fi and sends nothing for it. It only does so while this page is open. Meanwhile
the connection to Wi-Fi, Tailscale and the microphone are off, so Home Assistant and the agents wait. They come back by themselves a few seconds after you leave
the page. Timers and the stopwatch go on. It goes on when the screen is off, by itself or with the red button, so it can look around in your pocket. The watch does not
sleep fully meanwhile. It stops when you tap *Stop* or leave the page, and at 10% battery.
Afterwards the first screen says how long it ran and why it ended. When the screen comes back on, a line says how much was heard in the dark.
For half a second after the red button the glass and the other buttons do nothing, so the hand that presses it cannot end the scan.

On the radar a dot nearer to the middle has a stronger signal. The direction of a dot means nothing: the watch has one antenna and cannot know it. Tap a group for
the list, and something in the list for **all that is known about it**: what it is, who made it, what it measures, which services it has, how it is secured, how
often it was heard, and the message itself. *Walk to it* or the left button shows an arc that fills up when you get closer. Take a few steps and wait two
or three seconds each time.

- *Special* has the trackers (AirTag and others in Apple's network, Samsung SmartTag, tags of Google's Find Hub, Tile, Chipolo, Pebblebee), drones, camera
  makers, camera glasses of Meta/Luxottica and Snap, and the Flipper Zero.
- *Home* has smart home devices: what Home Assistant finds by Bluetooth, HomeKit, Matter devices that wait to be added, BTHome, Xiaomi, SwitchBot and Ruuvi, networks that
  devices open to be set up, and devices of makers such as Philips Hue, Shelly, Tuya, HomeWizard and Espressif. Thermometers that send their values openly show them.
- *Wi-Fi* has the networks. *Other* has the rest, such as phones, computers, headphones, and devices that are on somebody's Wi-Fi.
- The maker comes from public lists with 55,000 beginnings of addresses and 4,000 Bluetooth companies. Sometimes that is the maker of the chip and not of the
  device. *Known for* tells what a maker is known for, not what this device is. The name of a network is only a hint too.
- Devices on a Wi-Fi network are seen by the addresses on the outside of what they send, the first 24 bytes. The watch does not look at what is inside. It hears them only
  when they send something on 2.4 GHz while it listens to that channel, so give it some minutes. Devices with a made-up address, which phones have, are left out.
- *Owner away* means that the tracker itself says it has not been near its owner for a while. The details also say how long you have it around you. A neighbour's
  keys or your own bag look like that too, so it only means something when it comes along. A tracker changes its address, an AirTag that is
  away from its owner about once a day, and then counts as a new one.
- An AirTag close to its owner looks the same as an iPhone. Both are *Find My device, owner near* under *Other*.
- Drones: the European rules (EN 4709-002) have them send a serial number, over Bluetooth, Bluetooth Long Range, Wi-Fi beacon or Wi-Fi NAN. The watch hears the first and
  the third, and only on 2.4 GHz. A drone that uses another way, or that is lighter than 250 grams, can stay unseen.
- *Camera maker* only says who made the radio. It does not say that it films.
- Wi-Fi: channels 1 to 13, only 2.4 GHz, because this chip has no 5 GHz.

## Network

Tap *Scan*. The watch asks every address around its own on the Wi-Fi network who is there, which takes about 20 seconds, and then
looks for a web page on each device. A globe means that it has one. Tap a device for its address, maker, name and web pages. The code there
opens the first page on your phone, when that is on the same network.

- *Scan ports* tries about 1,050 usual ports. After that *Scan all ports* tries all 65,535. A device that answers "closed" is done in a few minutes. One that
  says nothing at all takes about a minute and a half for the usual ones, and an hour and a half for all of them.
- Use it on your own network, or where you have permission. Others may see a port scan as an attack.
- Phones that sleep can be missed: scan again. Some networks for guests keep devices apart, and then only the router shows.
- It looks at the 256 addresses around the watch, only IPv4, and only TCP ports. Of a secure page (https) it only says that it is there.
- Phones make up their hardware address, so their maker is unknown. Names come from the router and from the devices, and not all tell one.
- It uses the Wi-Fi connection, so leave Nearby first and give the watch a few seconds to connect again.

## Signal safari

Each kind of device that Nearby finds is a small monster: a router is a Routling, a camera a Peepeye. There are 38, from
common to legendary. A new one gets its own moment and goes into your collection. Tap the yellow line (*12 of 38 monsters*) to see it.
Shadows are the ones you still miss. Tap one to see what kind of device to look for, and swipe back to leave.

- The monster also stands above the details of a device. A device that says too little to know what it is has none.
- An AirTag or another tracker counts as *far from its owner* only after it was near you for ten minutes without its owner.
- It also collects while the screen is dark, as long as Nearby is running. You see the new ones when you look again.
- The collection stays on the watch, also after an update or an empty battery. It holds only the kind, the date and the number of trips,
  nothing about the devices themselves.
- The watch goes by what devices say about themselves and by the maker of their radio, so now and then a monster is not quite right.

## The log of Nearby

It has the time, the type, the name, what kind of device it is, the maker, the address and the signal strength. Something that stays around is in it once every five minutes. Phones that send no name are
only counted, not stored. There is room for about 76,000 sightings. After that the oldest make room. There are two ways to get it as a file for Excel:

- As a USB drive: *Log*, then *USB*. The watch restarts as a drive with `WICK-LOG.CSV` on it, which cannot be written to. Eject it in Windows or press a side button, and
  the watch restarts as usual. While it is a drive its USB port is gone, so flashing has to wait until then.
- Without that, over the normal port:

```
python setup.py log
```

Addresses of networks and devices can count as personal data. Keep the log to yourself.

## The calendar

It starts at what is going on now. Tap an appointment to see all of it. The left button goes to the next day. The
clock page shows what starts in the next three hours. The watch reads the calendar when you open the page, when something changes in
Home Assistant, and every 10 minutes. How soon Home Assistant itself notices a change depends on the integration.

## Wick follows your day

Wick shows what is coming on the clock page, in turns with what he does by himself. The line under the first one tells the same in words.

- He puts on his raincoat when it rains or will within three hours. That comes from the first weather in Home Assistant with a forecast per hour. Give one the label
  `stopwatch` to choose it. Home Assistant's own *Forecast Home* has it, some others only know whole days.
- He gets excited an hour before an appointment, and holds up the clock in the last ten minutes.
- He points at the garage door when it is open, and after ten minutes he feels guilty about it. The line below says how long it has been open.

## Wick

Wick lives on the clock page. Tap him, stroke him from side to side, or hold your finger on him to visit him. There you see what
he needs and can give him a snack or catch moths with him. He sleeps from 23:00 to 7:00. He can sulk for a moment, but he does not
get ill or die, and never buzzes for attention. His mood is stored in the watch, at most every 10 minutes, and is still there after
a restart. He also shows what is going on elsewhere. He draws himself at up to 20 pictures per second and slows down by himself
when the watch cannot keep up.

After a crash the watch restarts and shows what it knows about the cause. A photo of that screen is enough to look it up. Tap to
go on, or wait a minute.

## When it understands you badly

First listen to what the watch recorded. Say something to Hermes, connect USB and run:

```
python setup.py recording
```

That saves what you last said as `recording.wav`, exactly as it went to Hermes. Is it clear, but the text is wrong? Then the
speech recognition on your server is the weak spot: see [the setup](setup.md#prepare-the-other-side) for the model and `stt.language`. The recording is only in
the memory of the watch, and gone when it restarts or sleeps fully.

The microphone needs about a second after it is switched on before it hears anything. That is why it is on while the screen is
on. Until you hold the left button, the sound stays in a buffer of four seconds in the watch and is not sent anywhere.

## When touch does something else than you meant

Do the gesture that goes wrong a few times, connect USB and run:

```
python setup.py touch
```

That saves the last half minute of touching as `touch.txt`: where the finger was, what the watch made of it, and how long drawing
took. It has no texts or names in it. In the simulator, `replay touch.txt` repeats those touches on the PC.

## The settings on the watch

Swipe down from the top edge for the settings, on the first page from anywhere. There are two sliders, Wi-Fi and three
switches, and the watch remembers them:

- The sun: how bright the screen is. Drag it or tap somewhere on it.
- The speaker: how loud the timers are. You hear a bell when you let go.
- *Wi-Fi*: which network the watch is on. Tap it for others, see below.
- *Plugged in*, normally on: the screen stays on. After two minutes without use it dims a little and shifts a few dots every
  minute, because an AMOLED screen wears out where the same dots stay lit.
- *On battery*, normally off: the screen dims after 15 seconds and turns off after 30. After 5 minutes the watch sleeps fully
  and one press on the red button wakes it, which takes a few seconds. It then has to connect again. With the switch on it does none of that, and the battery empties fast.

- *Stay awake*, normally off: the screen still turns off, but on battery the watch never sleeps fully. It stays connected, so the doorbell,
  questions from agents and movement on the map still come through, and one press shows the screen at once. The battery empties much faster.
- The small line at the top is the date and time of the firmware.
- *Movement*, normally on: buzz and light up when someone on the map sets off.

With the switch for *Plugged in* off, the screen turns off after 30 seconds, but the watch stays connected. Swipe up or press the
right button to close the settings. The buttons work there too: left chooses a row, holding right changes it.

## Other Wi-Fi networks

You can add networks on the watch itself, such as the hotspot of your phone. Swipe down for the settings and tap *Wi-Fi*. Tap a network, type the password and tap *Join*. The key under your
finger shows large above it. Slide to another one if it is wrong: it counts when you let go. The left button is *Join* too, the right button goes back.

- The watch remembers a password once it worked, for eight networks next to the one in `settings.toml`. They stay when you load new software. Tap a saved network to
  join it now or to forget it.
- When it loses its network it joins a saved one that is in range by itself. The one from `settings.toml` goes first unless it is weak. It does not leave
  a network that works, so tap the other one to change.
- The hotspot has to be on 2.4 GHz. On an iPhone switch on *Maximize Compatibility* under Personal Hotspot and keep that screen open while the watch connects. On Android
  choose the 2.4 GHz band in the settings of the hotspot.
- From a hotspot the first contact with a device behind a router goes through a Tailscale relay, so it can take some seconds.
- Away from home only Tailscale addresses work. If `ha_host` is a local address such as `192.168.1.20`, use the Tailscale address of Home Assistant there.
- Passwords are stored in the watch like the one from `settings.toml`: not encrypted. They are never sent over USB, and where your finger is while you type
  is left out of `touch.txt`.
