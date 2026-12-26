# Changelog

## 0.2.0

Your heart, in your hands: hits that count for how hard they are, a breath to calm down, an engineer who looks after you, and a smaller, clearer overlay.

### Added
- **Breathe.** On a straight with nobody on top of you, take a breath: about a dozen beats fewer in ten seconds, once a minute. From the MFD's PULSE page, a key, or a button of your steering wheel.
- **Your engineer on the radio** looks after your heart: when you stay in the red, after a big hit, when you are tired, behind the safety car, when the rain comes, and at the flag. About eight lines a race, never the same twice, and he waits if another addon is talking. It is an AI voice, in English; turn it off and only the game's subtitles stay, or turn him off.
- **Real hits.** The game now tells what you hit and how fast: a touch hardly counts, a wall at speed takes you to the red zone, and the flash comes from the side of the hit. Polystyrene boards, kerbs and bottoming out don't count.
- **Rain.** A wet track keeps the heart up and tires you more. Your rivals too.
- **The report draws your heart from start to end,** lap by lap, with its peak and the safety car, and counts your hits.
- **The heart on the MFD:** heart rate, stamina and BREATHE on PULSE's page.
- **Any key you like** for the monitor, the effects and the breath: keyboard, mouse or pad, and one button of a steering wheel. The keys you had picked stay.

### Changed
- **A new monitor, card and report, drawn from scratch:** the card takes half the screen it took and the monitor a third less, with bigger letters. Rivals go by their surname.
- Contact with another car counts for how hard it was, not the same jolt every time.
- The keys only act on track, where you see what they do. Switching the effects off or on now says so.
- Settings in sections, and the ones that depend on another only show when they matter.
- **Needs Swofty Launcher 1.13.51 or later.**

### Fixed
- **A made-up report after the highlights.** Watching a race's highlights counted as another race, and PULSE closed it with a second report. The highlights are left alone now.
- **A flashback left its peak in the report.** What a flashback takes back is gone from the peak, the hits and the line too, also when it goes back slowly.
- **Going back to the garage could look like a flashback** and take spikes back.
- **NO SIGNAL stood frozen.** Its light blinks and its line moves again.
- **A race picked up from a mid-session save** was taken for the grid until the flag: no fights and the nerves of the start.

## 0.1.1
- **The monitor and the card are in the game's HUD editor** (the launcher's HUD slots, 1.10.21): move them, resize them, change their opacity or switch them off there like any other part of the HUD, and the game keeps where you put them. While the editor is open both show a preview. The Monitor and Monitor size settings are gone; the monitor key still shows and hides it.
- The monitor and the card only show while the game shows its race HUD: not in replays, cutscenes, photo mode or menus.
- Needs Swofty Launcher 1.10.21 or later. SDK headers updated to the launcher 1.10.35.
- From players' reports: the biometrics card names a rival by the launcher's own driver name first, and a team by its current name (a Sauber rival read "ALFA ROMEO", the game's old internal name).

## 0.1.0
First version.

- **A heart for every driver**, from what their car does: the session, the start, pace and G, the nearest car
  (defending counts more than attacking; never a lapped car), what is at stake, and spikes of adrenaline from contact,
  moments, places lost and gained, track limits and penalties. The safety car, a red flag, the pit lane and the flag
  calm it, and fatigue builds over a long session (about 0.5 after 90 minutes in clean air, about 0.7 with fights).
  Zones: CALM, FOCUSED, IN THE ZONE and RED ZONE.
- **The session's life:** everything stops at the session's end and stays off until the next session (a restart is a
  new attempt: the counts start again, the heart keeps beating). Nothing counts while paused. A flashback takes back
  the spikes after its point; a place given back within 30 s takes both spikes back; overtakes alone never push the
  adrenaline past half. A moment needs the pedals read.
- **Screen effect** (`fx/pulse.hlsl`, its formula in `fx/pulse_core.hlsli`): tunnel vision, a heartbeat throb, G
  greyout, the flash and blur of an impact, and fatigue. Every effect is off at exactly zero. Strength slider, Comfort
  style, Screen motion (Full, Reduced, Static), each effect on its own, and an optional key. The G is smoothed by time
  (the same at any frame rate); braking G needs the brake pedal.
- **Monitor:** heart rate, zone (a shape and a colour), a sweeping ECG trace and stamina, in a corner of your choice;
  a compact layout for Small and 720p; NO SIGNAL when the car can't be read. F9 shows and hides it.
- **DRIVER BIOMETRICS card** at the top of the screen: your heart against your rival's when you fight one car for a few
  seconds or touch, in a race. Not in or just out of the pit, behind the safety car, or while you watch another car.
- **PULSE REPORT** at the flag, at the end of your race or of a session (not after a restart): zone control score,
  peak and its cause, average, time in each zone, stamina, spikes and the time counted. F9 or Esc closes it; it goes
  after 16 s of time not paused.
- **Tuned on three real races** (Montreal, 13 Nov, replayed in the tests): a fight counts within 1 s and weighs less,
  standing on the grid is no fight, and the G greyout starts at the G the game really gives (1.4 G lateral, 2.2 G
  braking). The report sits on the left by default (**Report position**: left, right, centre), clear of the game's
  driver of the day; the monitor sits higher in the bottom corners, clear of the track.
- **Diagnostics in the log** (on by default): what PULSE reads from the game, to check it on every setup, including
  the live state's state, the session's phases and the ids the first collision and overtake come with.
