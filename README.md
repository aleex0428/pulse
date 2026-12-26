# PULSE

`alexs.pulse`, by Alex Sánchez. MIT licence.

Feel the driver's heart. PULSE gives every driver a heart rate that lives with the race: it climbs on the grid,
surges when the lights go out, rises in a fight and jumps after contact, and comes down behind the safety car. You
**feel** yours on screen and **see** it on a bedside monitor. In a race, a TV-style card compares your heart with your
rival's, and a report sums your session up when you take the flag. You can breathe to calm it down, and your engineer looks after
you on the radio.

## What it does

### The heart
Every car on the grid gets a heart, worked out many times a second from what the car does, read from the game's
memory (no UDP needed):
- **The session:** practice is calmer than qualifying, and qualifying is calmer than a race. On the grid, the nerves
  come before the lights.
- **The start:** a surge at lights out that settles over the first minute.
- **The work:** pace and sustained G in the corners.
- **A fight:** the nearest car on the road ahead or behind, within a second. Defending counts more than attacking.
  Standing on the grid is no fight, and neither is a lapped car.
- **What is at stake:** leading or running on the podium in a race, a lap that counts in qualifying.
- **Spikes of adrenaline:**
  - a hit, against another car or the world, as big as it was: a touch, a knock or a crash;
  - a moment (a spin, a trip off the road);
  - losing a place, and gaining one (a smaller spike);
  - a track limits warning;
  - a penalty.
- **The rain:** a wet track keeps the heart up (about eight beats at its wettest) and tires more.
- **What calms it:** the safety car (less behind the virtual one), a red flag, the pit lane and the chequered flag.
- **Fatigue:** it builds over a long session (about half way at the end of 90 minutes in clean air, more with
  fights), raises the heart for the same work and slows its recovery.

The heart rises in about two seconds and settles in about eight, slower when tired. Its zones are **CALM** (under
140), **FOCUSED**, **IN THE ZONE** (160 to 178, where a racing driver lives) and the **RED ZONE**.

### On screen: the effect
A post-process pass (`fx/pulse.hlsl`) works on the 3D picture, under the HUD:
- **Tunnel vision:** the edges darken and lose colour in the red zone.
- **Heartbeat:** a soft throb at the edges in time with the heart, when it beats fast.
- **G greyout:** the outside edge in fast corners, and the top edge under hard braking.
- **Impacts:** a white flash on the side of the hit and a radial blur that clears in about a second, as strong as the
  hit. A moment gets a shorter blur.
- **Fatigue:** late in a long race the picture turns a little softer, grainier and dimmer.

The centre of the picture, where you look, always stays clear. Nothing shows while paused, in replays, photo mode,
menus or cutscenes, or while you watch another car. Every effect is off at exactly zero: with the strength at 0, or
every effect switched off, the picture is untouched.

### Breathe
Take a breath on a straight, with nobody within half a second: the heart comes down about a dozen beats in ten seconds, and
climbs back little by little. The next one has to wait a minute. In a corner, on the brakes or with a car on top of you it says no,
and nothing is spent. Three ways to ask for it: **BREATHE** on the MFD's PULSE page (left or right), the **Breathe key**, or a
button of your steering wheel (**Wheel button**, then **Set wheel button**). A breath in time keeps you out of the red zone,
and that counts for the report's zone control.

### The engineer
Your race engineer looks after your heart in races and qualifying. He speaks when you stay in the red for twenty seconds,
when you have come back down, after a big hit, when you are tired, behind the safety car, when the rain comes, when a car
hunts you down in the last laps, on the grid and at the flag. About eight lines a race, usually a minute and a half apart, and never the
same twice. The game's own radio comes first, and another addon's lines too (SWITCHBOARD's faults, for example).

His lines are spoken by an **AI voice**: the stock voice **George** (`bm_george`) of
[Kokoro-82M](https://huggingface.co/hexgrad/Kokoro-82M), under the Apache License 2.0 (`LICENSE-KOKORO`). It is not a copy of
a real person. They are in English and go through the game's own engineer radio, with its volume and subtitles. **Engineer
voice** off leaves only the game's subtitles, if you have them on; **Engineer** off, silence.

### The monitor
A small bedside monitor between the game's tower and its map, with:
- the heart rate, with a heart that beats with it;
- the zone, with its own mark as well as its colour (a circle, a square, a diamond, a warning triangle);
- an ECG trace;
- the stamina left.

In the red zone its edge turns red and beats. While you breathe it says so, and when a breath can't be taken it says why.
While you watch another car, it follows that car, with its name or team. While a session is on but the car can't be read, it
says **NO SIGNAL**. **F9** (or the **Monitor key** you pick) shows and hides it.

The monitor and the card are entries of the game's own **HUD editor** (Settings > HUD): move them, resize them, change their
opacity or switch them off there, and the game keeps where you put them. They only show while the game shows its race HUD.

### The card
In a race, when you fight with a car for a few seconds, or touch one, a TV-style card compares your heart with your
rival's: positions, live ECG traces, heart rates and zones. A fight is WHEEL TO WHEEL when you attack and UNDER PRESSURE when
you defend. It counts one rival at a time, and never shows for a lapped car, in or just out of the pit, or behind
the safety car. Your rival goes by their surname, or by their team when the game doesn't tell it.

### The PULSE REPORT
It comes up when you take the flag or your race ends, or at the end of a qualifying, practice or time trial session (not after
a restart, nor after the highlights). It shows:
- a **zone control** score out of 100, with a word (ICE COLD, COMPOSED, STEADY, ON EDGE, RATTLED): the time at 160-178 BPM
  counts most;
- **your heart from start to end,** lap by lap, with its peak and the safety car;
- the peak, with what caused it and where, the average, the stamina left and the hits (touches don't count);
- the time in each zone.

It sits on the left of the screen by default, so the game's own end of race (driver of the day, the podium) stays
clear; **Report position** puts it on the right or in the middle. The monitor key or Esc closes it (Esc also opens the game's pause); otherwise it goes
after 16 seconds (the pause does not count), and never carries into the next session.

### Restarts and flashbacks
A restart is a new attempt: the counts start again and the heart keeps beating where it was. A flashback takes back
every spike that came after the point it goes back to, with its peak and its hits, and the places it shuffles are not
overtakes. A place given
back within 30 seconds takes both spikes back.

## Settings (ADDON SETTINGS)
- **Screen effects**, **Effects strength** (0 to 100, changes straight away), **Effects style** (Full or Comfort:
  no blur, flash, throb or grain, a softer tunnel, and fatigue only dims a little), **Screen motion** (Full; Reduced:
  half the throb and blur, the tunnel eases in and out; Static: nothing throbs, flashes, blurs or crawls) and each
  effect on its own: **Tunnel vision**, **Heartbeat**, **G greyout**, **Impacts**, **Fatigue**.
- **Engineer** and **Engineer voice.**
- **Biometrics card**, **Pulse report** and **Report position** (left, right or centre).
- **Monitor key** (F9), **Effects key** and **Breathe key** (none at first): any key, mouse or pad button. A key you had
  picked before 0.2.0 stays.
- **Wheel button** and **Set wheel button:** one button of your steering wheel, for the breath, the monitor or the effects.
- **Diagnostics in the log:** what PULSE reads from the game, in `loader.log`.

## Needs
- Swofty Launcher 1.13.51 or later. Steam.
- The experimental features `overlay`, `telemetry` and `postfx`.

## Good to know
- With another addon that has an MFD page of its own, the game shows all the rows on one page, under the first one's name.
- Your car is never touched: PULSE only changes what you see and hear.
- The rain, the hits' levels and the engineer are tested with the addon's automated tests, not yet in long races. Reports
  are welcome: use **Send logs** in the launcher.

## Build
```
native\build.bat test             :: the DLL, model_test, parts_test, plugin_test and fx_test (the shader's formula as C++)
native\build.bat shader           :: compiles fx\pulse.hlsl the way the launcher does
native\build.bat preview <dir>    :: the monitor, the card and the report as SVG files
```

The Swofty SDK headers in `native/include` are MIT, by Jacob Nardella (`LICENSE-SDK`). The letters are IBM Plex Sans Condensed
(SIL Open Font License, `data/fonts/OFL.txt`). A line of the engineer's that changes (`native/src/lines.inl`) needs its audio made
again: each file in `audio/` is named after its exact words.
