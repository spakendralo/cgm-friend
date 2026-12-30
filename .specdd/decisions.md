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

## DEC-0002: Keep the decision log in the .specdd folder

- **Date:** 2026-12-27 16:33
- **Decided by:** spake
- **Written in:** [.specdd/decision-log/plugin.md](decision-log/plugin.md), Log File: "The log is `.specdd/decisions.md`"

**Decision:** The decision log is the file `.specdd/decisions.md`, not a file in the project's root folder.

**Alternatives:**
- `decisions.md` in the project's root folder, where the log was first created.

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

## DEC-0004: Open the phone setup directly from the menu

- **Date:** 2026-12-27 16:57
- **Decided by:** spake
- **Written in:** [src/menu/menu.sdd](../src/menu/menu.sdd), Must: "`Phone setup` opens the setup page"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), DEC-21

**Decision:** Tapping the fifth row of the device menu starts the temporary access point and shows its QR code at once. The menu has
no pages for Wi-Fi networks any more: known networks are listed and forgotten on the phone page only.

**Alternatives:**
- Keep a page in between that lists the known networks and has a button for the setup, so that networks can be forgotten
  without a phone.

## DEC-0005: Call the menu row "Phone setup"

- **Date:** 2026-12-27 16:57
- **Decided by:** spake
- **Written in:** [src/menu/menu.sdd](../src/menu/menu.sdd), Must: "The menu opens on the top page"; [src/src.sdd](../src/src.sdd), Must: "After a minute offline"

**Decision:** The row of the device menu that opens the web page for Wi-Fi and all device settings is called `Phone setup`. The hint on
the glucose screen after a minute offline uses the same name.

**Alternatives:**
- `Web setup`
- `Wi-Fi & web`

## DEC-0006: Keep the phone setup open after a change

- **Date:** 2026-12-27 16:57
- **Decided by:** spake
- **Written in:** [src/websetup/websetup.sdd](../src/websetup/websetup.sdd), Must: "Setup stays open after a change"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), FR-21

**Decision:** The phone setup stays open after a tested Wi-Fi network was saved and after each saved setting. It ends with `Close` on
the device, a `Finish` button on the page, or after 10 minutes without use.

**Alternatives:**
- Close 10 seconds after a tested Wi-Fi network was saved unless the page is used again, as before, and stay open only
  after other settings.

## DEC-0007: Rename the module wifisetup to websetup

- **Date:** 2026-12-27 16:57
- **Decided by:** spake
- **Written in:** [src/websetup/websetup.sdd](../src/websetup/websetup.sdd), Spec: "Web Setup"; [src/src.sdd](../src/src.sdd), Structure: "./websetup"

**Decision:** The module `src/wifisetup` is renamed to `src/websetup`. Its class is `WebSetup`. It handles all
device settings of the menu as well as Wi-Fi.

**Alternatives:**
- Keep the name `src/wifisetup`, for a smaller change.

## DEC-0008: Make every setting changeable on the card, in the menu and on the phone page

- **Date:** 2026-12-27 18:13
- **Decided by:** spake
- **Written in:** [dexcom-friend.sdd](../dexcom-friend.sdd), Must: "Every setting can be changed"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), FR-24
- **Replaces:** DEC-0004

**Decision:** Every setting, existing or added later, can be changed in the settings file on the microSD card, in the menu on the
device and on the phone page (GitHub issue #29). The menu therefore lists, adds and forgets Wi-Fi networks again.
`Phone setup` in the menu still starts the access point and shows its QR code at once.

**Alternatives:** None recorded

## DEC-0009: Keep the Dexcom username and password on the microSD card only

- **Date:** 2026-12-27 18:13
- **Decided by:** spake
- **Written in:** [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), DEC-20; [src/settings/settings.sdd](../src/settings/settings.sdd), Must not: "Store the Dexcom username"

**Decision:** The Dexcom username and password are the only exception to DEC-0008. They stay in the settings file on the microSD
card and are not stored in the chip. The card with a valid settings file therefore stays required.

**Alternatives:**
- Store them unencrypted in the chip, like the added Wi-Fi passwords.
- Store them encrypted in the chip.
- Make the card optional.

## DEC-0010: Type text on the device with two taps on large keys

- **Date:** 2026-12-27 18:13
- **Decided by:** spake
- **Written in:** [src/menu/menu.sdd](../src/menu/menu.sdd), Must: "The text editor types a character with two taps"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), DEC-23 and NFR-2

**Decision:** Text is typed in the menu on keys about 9 mm wide: one tap on a group of characters, such as `abc`, and one on the
character. Passwords are masked except for the last typed character.

**Alternatives:**
- A full QWERTY keyboard with keys about 3 mm wide.
- A character picker with minus and plus.

## DEC-0011: Convert the thresholds when the unit changes on the device

- **Date:** 2026-12-27 18:13
- **Decided by:** spake
- **Written in:** [src/settings/settings.sdd](../src/settings/settings.sdd), Must: "A changed unit converts the thresholds"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), DEC-24

**Decision:** When the unit is switched between mg/dL and mmol/L in the menu or on the phone page, the four thresholds are converted
and rounded to the step of the new unit, for example 180 mg/dL to 10,0 mmol/L.

**Alternatives:**
- Reset the thresholds to the defaults of the new unit.

## DEC-0012: Offer three reminder volumes: quiet, normal and loud

- **Date:** 2026-12-27 18:47
- **Decided by:** spake
- **Written in:** [src/sound/sound.sdd](../src/sound/sound.sdd), Must: "Beeps are played at one of three codec volumes"; [src/settings/settings.sdd](../src/settings/settings.sdd), Must: "`reminder_volume` is"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), FR-17 and DEC-16

**Decision:** The volume of the reminder beeps is a setting with three levels (GitHub issue #27): quiet at -12 dB (register `0x32` =
`0xA7`), normal at 0 dB (`0xBF`), which is the default, and loud at about +12 dB (`0xD8`). In the settings file they are
written as `quiet`, `normal` and `loud`. This changes the fixed 0 dB of DEC-0003; the rest of DEC-0003 stays.

**Alternatives:**
- A fourth level, very quiet, at -24 dB.
- The five levels of the hardware check sketch, written in dB: -12, -4, 0, +12 and +24 dB.

## DEC-0013: Play a beep when a new reminder volume is saved

- **Date:** 2026-12-27 18:47
- **Decided by:** spake
- **Written in:** [src/src.sdd](../src/src.sdd), Must: "The reminder volume in effect"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), FR-17

**Decision:** Saving a changed reminder volume, in the menu or on the phone page, plays the high reminder beep once at the new
volume, also when reminders are switched off.

**Alternatives:**
- Play it only for a change in the menu.
- Play no preview.

## DEC-0014: Keep the Dexcom region on the microSD card only

- **Date:** 2026-12-27 18:59
- **Decided by:** spake
- **Written in:** [dexcom-friend.sdd](../dexcom-friend.sdd), Must: "Every setting can be changed"; [src/settings/settings.sdd](../src/settings/settings.sdd), Must not: "Store the Dexcom username"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), DEC-20 and FR-24
- **Replaces:** DEC-0009

**Decision:** The Dexcom region (US, outside US or Japan) can only be set in the settings file on the microSD card, not in the menu or
on the phone page. The Dexcom username, password and region are now the only exceptions to DEC-0008. The rest of DEC-0009 stays: the
username and password are not stored in the chip, and the card with a valid settings file stays required.

**Alternatives:**
- Keep the region changeable in all three places, as before.

## DEC-0015: Let the Christmas snowflakes fall gently

- **Date:** 2026-12-28 08:53
- **Decided by:** spake
- **Written in:** [src/display/display.sdd](../src/display/display.sdd), Must: "Snowflakes move 5 times per second"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), FR-25 and DEC-25

**Decision:** With the Christmas skin (GitHub issue #25), snowflakes fall gently in about 5 small steps per second and sway a
little. The whole frame is sent to the panel 5 times per second while the skin is on.

**Alternatives:**
- One step of a few pixels per second.
- Static snowflakes that only follow the drift of 1 px per minute.

## DEC-0016: Keep snowflakes off the glucose value only

- **Date:** 2026-12-28 08:53
- **Decided by:** spake
- **Written in:** [src/display/display.sdd](../src/display/display.sdd), Must: "Snowflakes are drawn over everything except"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), FR-25 and DEC-25

**Decision:** Snowflakes are drawn on top of the graph, the age and the status text, but keep clear of the glucose value and the
trend arrow.

**Alternatives:**
- Pass behind all content, so that only the black background and the tinted zones of the graph show snowflakes.
- Draw them on top of everything, also the value, as GitHub issue #25 first said.

## DEC-0017: Show snowflakes on every screen but the QR code page

- **Date:** 2026-12-28 08:53
- **Decided by:** spake
- **Written in:** [src/display/display.sdd](../src/display/display.sdd), Must: "Snowflakes appear on every screen but the setup page"; [dsd/glucose-viewing/dexcom-friend.md](../dsd/glucose-viewing/dexcom-friend.md), FR-25

**Decision:** The snowflakes appear on the glucose, status and menu screens. The page of `Phone setup` stays without them, so that
phones can scan its QR code.

**Alternatives:**
- Only the glucose screen.
- Every screen, also the page with the QR code.

## DEC-0018: License the project under GPLv3

- **Date:** 2026-12-29 08:38
- **Decided by:** spake
- **Written in:** Not in a spec

**Decision:** dexcom-friend is licensed under the GNU General Public License, version 3. The README presents it as a research project,
says that it is not a medical device and must not be used for medical treatment, and says that the creator guarantees nothing about the
device or any consequence caused by it.

**Alternatives:** None recorded

## DEC-0019: Name the project cgm-friend

- **Date:** 2026-12-29 08:45
- **Decided by:** spake
- **Written in:** [cgm-friend.sdd](../cgm-friend.sdd), Spec: "cgm-friend"

**Decision:** The project is named cgm-friend instead of dexcom-friend. Old references, such as those in this log, can stay. The
description can still name Dexcom, so that it is understandable that the device works with a Dexcom.

**Alternatives:** None recorded

## DEC-0020: Leave the reason out of the decision log

- **Date:** 2026-12-30 15:47
- **Decided by:** spake
- **Written in:** [.specdd/decision-log/plugin.md](decision-log/plugin.md), Fields and Entry Format
- **Replaces:** DEC-0001

**Decision:** cgm-friend keeps a log of the decisions that have been taken. Each entry has the date, the text of the
decision as it was taken, a link to the spec where it is written, and who took it. The alternatives are included when
available. Entries have no reason, and the reasons in DEC-0001 to DEC-0019 were removed as a one-time exception. Apart
from that, the logged text stays fixed, even if the decision changes later.

**Alternatives:**
- Keep the reason in each entry, as before.
