# Wick's animations

145 clips, 632 KB. `clips.js` says what happens in each clip, `rig.js` is the puppet, `lib.js` packs it all, `../art.js` holds the drawings.

    npm install && npm run build     # writes firmware/wick_anim.*, gallery/wick-data.js, clips.json

## In the firmware

Copy the files in `firmware/` to `core/`. They replace `avatar.*`, `wick_data.h`, `assets/wick` and `tools/make_wick.py`.

- `drawClip(canvas, cx, cy, size, Clip::Allow, msSinceStart, level, hat)` draws one moment of a clip.
  `clipDuration()` and `clipLoops()` tell when a one-time clip is over.
- `drawAvatar()` works as before, with a microphone level as extra last argument. When idle, Wick now and then does something else.
- `drawScene()` is gone: use `Clip::GarageOpen`, `GarageClose`, `Map`, `Claude` and `Hermes`.
- `wickFrameMs()` is the time to wait between two pictures. Use it instead of the fixed 50 ms.

## Turning it down

At the top of `avatar.h`: `kWickFps` (20) and `kWickSmooth` (4, 2 or 1). With `kWickAuto` both go down by themselves when
Wick takes more than 40% of the time between two pictures.

Working memory: 29 KB, fixed. The data stays in flash. The player allocates nothing and uses single-precision floats.

## Wick as a pet

`firmware/pet.h` and `pet.cpp` hold his behaviour (no M5 or ESP code, no allocation), `pet_room.h` draws his own screen.

- Call `begin()` once with the saved `PetSave` or nullptr, and `tick()` before every picture. `epoch` is UTC, `hour` and `minute` are local.
- On the clock page draw `clip()` with `ms - clipAt()`, and show `line()` in place of the status line when it is not empty.
- Send `Tap`, `Hold` and `Stroke` with x and y, all in screen coordinates. Send `Stroke` for every touch reading while the finger moves over him.
  When `stroking()` is true as the finger lets go, do not change the page. `Tap` goes to him everywhere while `roomOpen()` is true.
- While `roomOpen()`: `drawPetRoom(canvas, pet, ms, text)` instead of the clock. `closeRoom()` belongs to the right button.
- `wantsSave()`: write `save()` to flash. Also do that before full sleep. The needs follow the wall clock, so sleep is no problem.
- He brings his own night, morning, Christmas, New Year and birthday, so those can go from `Ui::clip()` for the clock page.

How fast needs go down, how friendship grows and what he does by himself is at the top of `pet.cpp`.
