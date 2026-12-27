# Decision Log

## DEC-0001: Keep a log of decisions

- **Date:** 2026-12-27 16:26
- **Decided by:** spake
- **Written in:** [.specdd/decision-log/plugin.md](decision-log/plugin.md), Purpose: "Keep a dated, permanent record of the decisions"

**Decision:** dexcom-friend keeps a log of the decisions that have been taken. Each entry has the date, the text of the
decision as it was taken, a link to the spec where it is written, and who took it. The alternatives and the reason for
the choice are included when available. The logged text stays fixed, even if the decision changes later.

**Alternatives:**
- An intake log, as in the book *Agentic Spec-Driven Development*: every message the user writes to the AI is recorded
  word for word in `intake.md`.
- Both logs together.

**Reason:** Not given

## DEC-0002: Keep the decision log in the .specdd folder

- **Date:** 2026-12-27 16:33
- **Decided by:** spake
- **Written in:** [.specdd/decision-log/plugin.md](decision-log/plugin.md), Log File: "The log is `.specdd/decisions.md`"

**Decision:** The decision log is the file `.specdd/decisions.md`, not a file in the project's root folder.

**Alternatives:**
- `decisions.md` in the project's root folder, where the log was first created.

**Reason:** The decision log is a plugin of SpecDD, so its file belongs in the SpecDD folder.

## DEC-0003: Play three tones for each reminder beep

- **Date:** 2026-12-27 16:54
- **Decided by:** spake
- **Written in:** [src/sound/sound.sdd](../src/sound/sound.sdd), Must: "There are two beeps";
  [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), `FR-17` and `DEC-16`

**Decision:** Each reminder sound is 3 beeps instead of 1, separated by silent pauses. Each tone keeps its length of
400 ms, its frequency (600 Hz for low, 2000 Hz for high) and the codec volume of 0 dB (register `0x32` = `0xBF`). Each
pause is 66% of the tone length, 264 ms, so the whole sequence takes 1728 ms. The speaker amplifier stays on across the
whole sequence, and playback stays in the sound task outside the main loop.

**Alternatives:**
- One beep of 400 ms for each reminder sound, as before.

**Reason:** The single reminder beep is not heard enough and is easy to miss.
