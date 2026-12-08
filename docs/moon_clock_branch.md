# moon-clock-pet branch

A derivative branch for the M5Stack StopWatch (round AMOLED) that adds a moon-phase clock and a virtual pet.
It is forked from Corvelis/stackchan-pet-fw.

## Features

- **Moon-phase clock**: moon phases and sky colours that follow the seasonal sunrise and sunset (sunset glow, night). Rain, snow, leaves, and petals.
- **Pet (Clawd)**: hops on the moon. The character rotates every 3 days. If the 3-day average mood is 30 or lower it evolves into a bat or mushroom; at 15 or lower, into a hooded skull cat. It sleeps from 1:00 to 6:00. The blue robot turns into a car every minute.
  The evening before a change (22:00) the pet turns into an egg; touching it between 6:00 and 22:00 the next day hatches it in a puff of smoke.
- **Pets (32 in total)**: Clawd, bunny, robot, sheep, bear, bat, mushroom, skull cat, the red- and purple-jacket kids (8 expressions chosen from the pet's state, with dozing and thinking mixed in at random), ghost, red panda, pudding, hedgehog, onigiri, tin robot, and 16 chemical-formula pets. The 3-day average mood decides the next one: 15 or lower, the purple-jacket kid; above 15 and below 30, a bat, mushroom, or skull cat; 30 or higher, a guest on odd periods (ones you have not met come first) and Clawd on even periods; 70 or higher, the red-jacket kid instead of Clawd on even periods (good care only).
- **Step goal**: the steps page shows a daily goal (1000-30000) and a 7-day bar chart. Reaching it cheers the pet up and gives +10 mood (once a day).
- **Encyclopedia**: open it by swiping. It records every pet you have met; tap one for its name and a hint. Use the "<" and ">" beside the title to change page.
- **Care**: hungry at 7, 12, and 18 o'clock; up to 3 poops; food, toilet, and medicine buttons. Mood (0-100) shows as body colour (black, purple, orange, yellow, pink from worst to best). Over 350 kcal of sweets a day fattens the pet and lowers mood. 200 steps give +1 mood, and petting raises it. State is saved on the device. From 22:00 to 7:00 no new poop, hunger, or sickness appears.
- **Alarm**: time and ON/OFF per day, Sunday to Saturday. While it rings the pet hops and says "wake up". SNOOZE on screen or button A rings again in 5 minutes; STOP or button B stops it.
- **Seasonal events**: on these days the pet greets you the first time you look in the daytime (+3 mood, once a day) and a decoration appears on the ground: New Year (1/1-3), Setsubun (2/3), Valentine's Day (2/14), Hinamatsuri (3/3), Children's Day (5/5), Tanabata (7/7), moon viewing (the day closest to a full moon between Sep 8 and Oct 10), Halloween (10/31), Christmas (12/24-25), and New Year's Eve (12/31).
- **Outings**: when the day's steps reach 1500, 4000, and 8000 the pet walks off to the right and comes back 70-120 s later with a souvenir (+3 mood). It stays home when hungry, with poop, sick, or asleep. There are 12 souvenirs, shown on the third page of the encyclopedia.
- **Phone page**: use it while the device is on Wi-Fi. On the info screen (hold A+B for 1 s) press "Home QR" in the Network page and scan it, or open `http://(device IP)/home`. The home page links to:
  - the Wi-Fi setup (`/wifi`);
  - the pet page (`/pet`): the current mood and pet, today's steps, a 7-day mood graph (one sample every 30 minutes), a 7-day step graph, the alarm settings (time and ON/OFF per day, saved on the device as soon as you change them), the encyclopedia (with pictures), and the souvenirs.
  The data is read and updated through `/api/pet`, `/api/pet/sprite?id=N`, and `/api/alarm` (POST).
- **Mini games**: play them from the games page.
  - Rock-paper-scissors with a "look that way" round: pick the direction to point at (or look toward). A win gives +4 mood.
  - Timing jump: tap to jump over posts coming from the right; tap again in the air for a double jump. +1 mood per 3 jumps (up to +5).
  - Mood from games is capped and refills by 1 every 5 minutes.
- **Other**: the screen turns off after 20 seconds (not while charging) and wakes when picked up and held level. The Japanese font is reduced to hiragana and katakana (kanji are not drawn).

## Controls

| Action | Result |
| --- | --- |
| Button A (clock page) | Drop one sweet |
| Button B | Toggle the display |
| Hold A+B for 1 s | Show/hide the info screen |
| Swipe left/right | Change page (clock, pomodoro, alarm, steps, games, encyclopedia, settings) |
| Settings page | SET TIME, RESET BODY, WI-FI RECONNECT, RESET MOOD, CARE / PET / EVENT (for testing) |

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
| `src/MoonClockPets2.h` | Ghost, red panda, pudding, hedgehog, onigiri, tin robot |
| `src/MoonClockPets3.h` | 16 chemical-formula pets |
| `src/MoonClockHero.h` | Red- and purple-jacket kids (8 expressions) |
| `src/MoonClockRobot.h` | Robot and car frames |
| `src/MoonClockSleep.h` | Sleeping frames |
| `src/MoonClockMoonTexture.h`, `MoonClockSky.h` | Moon and sky image data |
| `src/MoonClockJaFont.h/.cpp` | Reduced Japanese font |
| `src/MoonClockWeb.h` | Phone page (HTML) |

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
