# moon-clock-pet branch

A derivative branch for the M5Stack StopWatch (round AMOLED) that adds a moon-phase clock and a virtual pet.
It is forked from Corvelis/stackchan-pet-fw.

## Features

- **Moon-phase clock**: moon phases and sky colours that follow the seasonal sunrise and sunset (sunset glow, night). Rain, snow, leaves, and petals.
- **Pet (Clawd)**: hops on the moon. The character rotates every 3 days. If the 3-day average mood is 30 or lower it evolves into a bat or mushroom; at 15 or lower, into a hooded skull cat. It sleeps from 1:00 to 6:00. The blue robot turns into a car every minute.
- **Care**: hungry at 7, 12, and 18 o'clock; up to 3 poops; food, toilet, and medicine buttons. Mood (0-100) shows as body colour (black, purple, orange, yellow, pink from worst to best). Over 350 kcal of sweets a day fattens the pet and lowers mood. 200 steps give +1 mood, and petting raises it. State is saved on the device.
- **Alarm**: time and ON/OFF per day, Sunday to Saturday.
- **Other**: the screen turns off after 20 seconds (not while charging) and wakes when picked up and held level. The Japanese font is reduced to hiragana and katakana (kanji are not drawn).

## Controls

| Action | Result |
| --- | --- |
| Button A (clock page) | Drop one sweet |
| Button B | Toggle the display |
| Hold A+B for 1 s | Show/hide the info screen |
| Swipe left/right | Change page (clock, pomodoro, alarm, settings) |
| Settings page | SET TIME, RESET BODY, WI-FI RECONNECT, RESET MOOD, CARE TEST, PET TEST |

Set the time from SET TIME on the settings page.

## Build and flash

```
pio run -e m5stack-stopwatch
pio run -e m5stack-stopwatch -t upload
```

Notes:

- `src/AiBackendClient.*` is not part of this branch. If you keep an untracked copy locally, move it away before building.
- Make sure no other app holds the serial port. On a connection error, replug the cable or hold the reset button for about 3 seconds, then retry.

## Main files

| File | Contents |
| --- | --- |
| `src/MoonClockView.h/.cpp` | Clock, sky, moon, care, and alarm |
| `src/MoonClockCharacter.h` | Clawd pixel art |
| `src/MoonClockPets.h` | Other pets (bunny, robot, sheep, bear, bat, mushroom, cat) |
| `src/MoonClockRobot.h` | Robot and car frames |
| `src/MoonClockSleep.h` | Sleeping frames |
| `src/MoonClockMoonTexture.h`, `MoonClockSky.h` | Moon and sky image data |
| `src/MoonClockJaFont.h/.cpp` | Reduced Japanese font |

## Working with the branch

- Develop on `moon-clock-pet`; do not push directly to the upstream `main`.
- To pull in upstream updates:

```
git remote add upstream https://github.com/Corvelis/stackchan-pet-fw.git
git fetch upstream
git merge upstream/main
```

  `main.cpp`, `FaceController.cpp`, `AudioController.*`, and `platformio.ini` are also modified here; on conflict, keep both sets of changes.
- The license is MIT, the same as upstream. Do not remove `LICENSE`.
