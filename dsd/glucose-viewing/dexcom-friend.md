# Solution Design: dexcom-friend

## Objective

Show the wearer's live glucose reading on a small, always-on AMOLED device that fetches it directly from Dexcom Share
over Wi-Fi.

## Basis of This Draft

The owner chose the board, Dexcom Share, the IDE and a separately built version of this kind of device. Claude proposed
the remaining behavior and numbers. The owner reviewed every proposed item on 2026-12-25; each cites that review in its
source.

## Scope

This Solution covers the firmware on one device: settings, Wi-Fi, Dexcom Share access and the display.

The wearer uses a Dexcom G7, signs in to Dexcom with a username and has an account in the outside-US region (owner,
2026-12-25). Email and phone-number logins are not required.

Possible later additions, not part of this design: sound alerts beyond the reminder beep (`FR-17`), battery operation and Nightscout as a second data
source.

## Current State

As of 2026-12-19, the firmware only starts the display and shows the project name with a running counter. It builds, but
has not been confirmed on the board. Settings, Wi-Fi, Dexcom Share and the glucose screen are not implemented. Everything
below describes the target state.

## Applicable Domain Requirements

- `glucose-viewing#BR-1`: the glucose screen shows value, trend and age.
- `glucose-viewing#BR-2`: the device applies the staleness limit in `FR-4`.
- `glucose-viewing#BR-3`: connection and login failures reach the screen as readable messages.
- `glucose-viewing#BR-4`: the unit is a stored setting; the value's number format identifies it, without a unit label.
- `glucose-viewing#BR-5`: the glucose screen shows a reminder after the time limits in `FR-16`.
- `glucose-viewing#CON-1`: the instructions screen, shown until a settings file exists, includes the notice.
- `glucose-viewing#CON-2`: the device connects only to the configured Dexcom region, without a server in between.

## Functional Requirements

- **FR-1 - MUST:** The device logs in to Dexcom Share with the publisher account in a configurable region: US, outside
  US or Japan. The region is set in the settings file only (`DEC-20`).
    - **Source:** user instruction, 2026-12-18 (Dexcom Share); owner confirmation, 2026-12-25 (publisher account; login and region handling follow pydexcom)
    - **Realized by:** SpecDD /src/dexcom/dexcom.sdd
    - **Verified by:** `AC-1`
- **FR-2 - MUST:** The device fetches a new reading about every 5 minutes, timed from the previous reading's timestamp.
    - **Source:** glucose-viewing#BR-1; owner confirmation, 2026-12-25 (the sensor produces a reading every 5 minutes)
    - **Realized by:** SpecDD /src/dexcom/dexcom.sdd
    - **Verified by:** `AC-2`
- **FR-3 - MUST:** The device recovers from an expired session or a lost network without user action.
    - **Source:** owner confirmation, 2026-12-25 (an unattended display must recover on its own)
    - **Realized by:** SpecDD /src/dexcom/dexcom.sdd, SpecDD /src/wifi/wifi.sdd
    - **Verified by:** `AC-3`
- **FR-4 - MUST:** When the newest reading is older than 15 minutes, it is treated as stale and replaced by a "no
  recent data" state. This applies whatever the cause: a network failure, a Dexcom error, or Dexcom having no newer
  reading.
    - **Source:** glucose-viewing#BR-2; owner confirmation, 2026-12-25 (15 minutes, about three missed readings)
    - **Realized by:** SpecDD /src/display/display.sdd
    - **Verified by:** `AC-4`
- **FR-5 - MUST:** The value is coloured by five bands: urgent low, low, in range, high and very high. The four
  thresholds between them are configurable in the chosen unit, with defaults of 54, 70, 180 and 250 mg/dL, or 3,0,
  3,9, 10,0 and 13,9 mmol/L. They can be changed in the settings file and on the device (`FR-18`).
    - **Source:** owner instruction, 2026-12-25 (five bands, all thresholds configurable in the chosen unit; colour lets
      the viewer judge the value faster)
    - **Realized by:** SpecDD /src/display/display.sdd, SpecDD /src/settings/settings.sdd
    - **Verified by:** `AC-5`
- **FR-6 - MUST:** The owner can change settings without re-flashing, and they survive a restart.
    - **Source:** owner confirmation, 2026-12-25 (passwords and networks change during the device's life)
    - **Realized by:** SpecDD /src/settings/settings.sdd
    - **Verified by:** `AC-6`
- **FR-7 - MUST:** Each tap on the screen steps to the next brightness level in a fixed cycle that ends with the
  display off: high (255), medium (128), low (32), off. A tap while the display is off starts the cycle again at high,
  unless the idle timeout turned it off (`FR-13`). A tap on a reminder button (`FR-16`) or in the configuration menu
  (`FR-18`) does not step it. After
  power-up the display starts at low, unless the settings file names another level.
    - **Source:** owner instruction, 2026-12-25 (a bedside device needs dimming; levels and starting level); ISSUE-15
    - **Realized by:** SpecDD /src/display/display.sdd
    - **Verified by:** `AC-7`

- **FR-8 - MUST:** In the half of the screen next to the value (`FR-9`), a graph shows the readings of the chosen time
  window, the last 1, 3 or 6 hours (`FR-10`), as dots at their own times, with the newest as a hollow ring. Its background is tinted by band, lines mark the low and high thresholds with their
  values, and its vertical scale is fixed from 40 mg/dL (2,2 mmol/L), the lowest value Dexcom reports, up to the very
  high threshold; a reading above it is drawn at the top edge.
    - **Source:** owner instruction, 2026-12-25 (modelled on the Dexcom watch app; 3-hour window, tinted zones, white
      dots; fixed scale from 40 mg/dL to the very high threshold); ISSUE-14 (1-hour and 6-hour windows)
    - **Realized by:** SpecDD /src/display/display.sdd, SpecDD /src/dexcom/dexcom.sdd, SpecDD /src/glucose/glucose.sdd
    - **Verified by:** `AC-10`, `AC-12`

- **FR-9 - MUST:** The glucose screen is split into two halves of equal height, one with the value, trend, age and
  status, the other with the graph. The halves swap places every hour. Every screen, including status screens, also
  drifts within ±4 px on both axes, 1 px per minute, along a path that covers every offset.
    - **Source:** ISSUE-10 (the always-on AMOLED panel can burn in); owner decisions, 2026-12-25 (equal halves so the
      band zones never stay on the same rows, hourly swap, 1 px per minute drift, drift on status screens)
    - **Realized by:** SpecDD /src/display/display.sdd
    - **Verified by:** `AC-11`

- **FR-10 - MUST:** A horizontal swipe switches the graph window: to the left to the next longer one, to the right to
  the next shorter one, in the order 1, 3, 6 hours, stopping at both ends. A swipe never changes the brightness, and a
  swipe while the display is off only turns it back on, like a tap (`FR-7`). The device starts with 3 hours after
  every power-up and does not remember the chosen window.
    - **Source:** ISSUE-14; owner decisions, 2026-12-26 (left is longer, no wrap-around, always start at 3 hours, taps
      judged when the finger lifts)
    - **Realized by:** SpecDD /src/display/display.sdd
    - **Verified by:** `AC-12`

- **FR-11 - MUST:** The owner can configure up to 5 Wi-Fi networks in the settings file, for example home and a phone
  hotspot, and add up to 5 more on the device (`FR-20`). The device joins one that is in range and moves to another when
  its network is lost or rejects the password.
    - **Source:** owner decision, 2026-12-26 (GitHub issue #12; up to 5 numbered networks); ISSUE-23
    - **Realized by:** SpecDD /src/settings/settings.sdd, SpecDD /src/wifi/wifi.sdd
    - **Verified by:** `AC-13`

- **FR-12 - MUST:** The glucose screen shows the local time as `HH:MM` in 24-hour format and updates it every minute,
  whether or not new readings arrive, so a stopped clock shows that the device has frozen. With a current value the
  clock sits in the age row before the age; without one it has its own row above the headline. Local time comes from
  the optional `timezone` setting, and otherwise from the UTC offset Dexcom reports with the newest reading (`DEC-12`).
  Until the time and a local offset are known, the clock shows `--:--`.
    - **Source:** ISSUE-16; owner decisions, 2026-12-26 (age row, dashes before the time is known, Dexcom offset with
      an optional override, 24-hour format only)
    - **Realized by:** SpecDD /src/display/display.sdd, SpecDD /src/timezone/timezone.sdd, SpecDD /src/settings/settings.sdd,
      SpecDD /src/dexcom/dexcom.sdd, SpecDD /src/glucose/glucose.sdd
    - **Verified by:** `AC-14`

- **FR-13 - MUST:** During the day, when the display is on and nobody has touched it for a configurable number of
  hours, 6 by default, the display turns off. Only daytime counts toward the timeout: night, a configurable span of
  local time from 22:00 to 07:00 by default, and any time while the local time is unknown (`FR-12`) pause it. A
  display turned off this way turns back on at its earlier brightness when it is touched, when night begins or when a
  reminder appears (`FR-16`); that
  touch does not also step the brightness or switch the graph window. A timeout of 0 hours disables this. The device
  keeps fetching readings while the display is off.
    - **Source:** ISSUE-15 (save the panel while nobody is looking, less burn-in; stay on at night as a bedside
      display); owner decisions, 2026-12-26 (night hours and timeout as settings with these defaults, turn back on at
      night start, no switch-off while the local time is unknown)
    - **Realized by:** SpecDD /src/display/display.sdd, SpecDD /src/settings/settings.sdd
    - **Verified by:** `AC-15`

- **FR-14 - MUST:** The picture turns with the device between upright and upside down, like a phone's auto-rotate, so
  the reading and the graph are upright either way. The board's motion sensor decides, and a new position must be
  held for 1.5 s before the picture turns, so carrying or bumping the device does not flip it. Lying flat or on a long
  edge keeps the last rotation. Touch turns with the picture. Turning the device does not count as a touch
  (`FR-13`). The optional `rotation` setting fixes the picture at `0` or `180` instead of `auto`. Without a working
  sensor the picture stays upright.
    - **Source:** ISSUE-17; owner decisions, 2026-12-26 (0° and 180° only, a `rotation` setting with `auto` as the
      default, 1.5 s hold, turning does not wake the display)
    - **Realized by:** SpecDD /src/orientation/orientation.sdd, SpecDD /src/display/display.sdd,
      SpecDD /src/settings/settings.sdd
    - **Verified by:** `AC-16`

- **FR-15 - MUST:** When the last attempt to fetch brought no new reading, whatever the cause, a blinking no-entry sign,
  a red disc with a white bar, takes the place of the trend arrow. The value stays steady in its band colour (`FR-5`).
  The sign follows the result of the attempt, not the age of the reading, and goes away with the next new reading, or
  when the reading becomes stale and is replaced (`FR-4`). It blinks 1 s on and 1 s off, by day and by night.
    - **Source:** ISSUE-19 (show that the value may be out of date before it is stale, and stop showing a trend that
      may no longer be true); owner decisions, 2026-12-26 (no-entry sign, no separate time limit, blink rate, also at
      night)
    - **Realized by:** SpecDD /src/display/display.sdd
    - **Verified by:** `AC-17`

- **FR-16 - MUST:** When the readings have been above the high threshold for 2 hours, or below the low threshold for
  30 minutes, the glucose screen shows a reminder such as `High for 2 h` or `Low for 35 min` below the age. Both
  limits are settings in minutes, and 0 turns that reminder off. The reminder is hidden while the trend already points
  back toward range, and is never shown for a stale reading (`FR-4`). While it is shown, two buttons take the graph's
  place. `Snooze` hides the reminder for 30 minutes when high and 10 minutes when low. `Ignore` hides it until the
  value has left that side of the range. A drop to urgent low ends both. A reminder turns the display back on if the
  idle timeout turned it off (`FR-13`), but not if the owner turned it off by tapping.
    - **Source:** glucose-viewing#BR-5; ISSUE-13; owner decisions, 2026-12-26 (high and low only, wake only after the
      idle timeout, default limits, snooze times, ignore, urgent low reminds again)
    - **Realized by:** SpecDD /src/display/display.sdd, SpecDD /src/settings/settings.sdd
    - **Verified by:** `AC-18`

- **FR-17 - MUST:** When a reminder (`FR-16`) appears, the device beeps: three low tones for low, three high tones for
  high. Without an answer it beeps again every minute, until the reminder is
  snoozed, ignored or no longer applies. It beeps by day and by night, also while the display is off. The volume is a
  setting: loud, normal (the default) or quiet. A volume saved on the device or on the phone page is heard at once as a
  single high beep.
    - **Source:** owner instructions, 2026-12-26 (beep, 0 dB, low and high tone, every minute without an answer);
      ISSUE-11; ISSUE-26 (three tones); ISSUE-27 and owner decisions, 2026-12-27 (three volumes, preview); ASSUMPTION: also at night, because a long low matters most while asleep
    - **Realized by:** SpecDD /src/sound/sound.sdd, SpecDD /src/settings/settings.sdd, SpecDD /src/display/display.sdd,
      SpecDD /src/src.sdd
    - **Verified by:** `AC-19`, `AC-30`

- **FR-18 - MUST:** Touching the glucose screen with two fingers opens a configuration menu in which the owner can
  change the settings, in five groups: the unit and the thresholds of `FR-5`; the reminder limits of `FR-16`, a switch
  for all reminders and the volume of the beeps (`FR-17`); the starting brightness (`FR-7`), the rotation (`FR-14`) and the skin (`FR-25`); the night hours and the idle timeout
  (`FR-13`); the time zone (`FR-12`). It also adds and forgets Wi-Fi networks (`FR-20`).
  Changing the unit converts the thresholds (`DEC-24`). Tapping a setting opens an editor with minus and plus buttons, or a page with its choices, that allow only
  valid values. A change applies only when it is saved, and then at once, without a restart. The menu closes by its
  close button or after 60 s without a touch, which drops an unsaved change. While the display is off, two fingers only
  turn it on, like a tap. The same settings can be changed on the phone page (`FR-23`).
    - **Source:** ISSUE-20; ISSUE-22; owner decisions, 2026-12-26 (list with an editor per threshold) and 2026-12-27
      (groups, a reminder switch that keeps the limits); ISSUE-29 (unit, time zone and networks); ASSUMPTION: the 60 s
      timeout and the step sizes, proposed by Claude
    - **Realized by:** SpecDD /src/menu/menu.sdd, SpecDD /src/display/display.sdd,
      SpecDD /src/orientation/orientation.sdd, SpecDD /src/src.sdd
    - **Verified by:** `AC-20`, `AC-22`, `AC-28`

- **FR-19 - MUST:** Settings saved in the menu or on the phone page (`FR-23`) survive a restart and override those in the settings file until the
  owner resets all of them there, after a confirmation, or changes a setting of the same group in the settings
  file. A change of the unit in the file does this for the thresholds.
    - **Source:** ISSUE-20; ISSUE-22; owner decisions, 2026-12-26 (reset asks to confirm, a newer edit of the file wins)
      and 2026-12-27 (one reset for all groups)
    - **Realized by:** SpecDD /src/settings/settings.sdd, SpecDD /src/menu/menu.sdd, SpecDD /src/src.sdd
    - **Verified by:** `AC-21`

- **FR-20 - MUST:** The owner can add Wi-Fi networks without editing the settings file, in the menu (`FR-18`) and on a
  page that a phone opens over a temporary access point of the device (`DEC-21`). Both also list the known networks by
  name and forget added ones. A network is saved after the device has joined it, or untested when the owner chooses that after a failed test,
  for a network that is not in range. The result of a test on the page is shown there and on the screen.
    - **Source:** ISSUE-23; ISSUE-29 (in the menu); owner decision, 2026-12-27 (phone web page)
    - **Realized by:** SpecDD /src/websetup/websetup.sdd, SpecDD /src/menu/menu.sdd, SpecDD /src/wifi/wifi.sdd, SpecDD /src/display/display.sdd
    - **Verified by:** `AC-23`, `AC-29`

- **FR-21 - MUST:** The phone page is started from `Phone setup` in the configuration menu (`FR-18`), which opens the
  access point at once. When the device has been offline for a minute, the status text points there. The access point
  never opens by itself, except at startup when no network is known at all. It stays open after a change, so that the
  owner can make several, and closes with `Close` on the screen, with `Finish` on the page, and after 10 minutes without
  use.
    - **Source:** ISSUE-23; ISSUE-24; owner decisions, 2026-12-27 (menu with a hint when offline; `Phone setup` opens the
      page directly; it stays open after a change); ASSUMPTION: the time limit, proposed by Claude
    - **Realized by:** SpecDD /src/menu/menu.sdd, SpecDD /src/websetup/websetup.sdd, SpecDD /src/src.sdd
    - **Verified by:** `AC-23`, `AC-24`, `AC-26`

- **FR-22 - MUST:** Added networks survive a restart and are used together with those of the settings file. For a name in
  both, the added password is used. They stay until the owner forgets them one by one or all at once with `Reset`
  (`FR-19`), whose confirmation names them. An edit of the file does not remove them. The Wi-Fi keys of the file are
  optional.
    - **Source:** ISSUE-23; owner decisions, 2026-12-27 (stored in the chip, optional keys, `Reset` forgets them);
      ASSUMPTION: precedence, proposed by Claude
    - **Realized by:** SpecDD /src/settings/settings.sdd, SpecDD /src/menu/menu.sdd, SpecDD /src/src.sdd
    - **Verified by:** `AC-24`, `AC-25`

- **FR-23 - MUST:** On the phone page the owner can also change every setting of the configuration menu, in the same
  groups (`FR-18`), and reset them together with the added networks (`FR-19`, `FR-22`). Each group is saved on its own,
  is refused as a whole when a value is not valid, and applies at once. Before a reset, the page names what will change.
    - **Source:** ISSUE-24; ASSUMPTION: one `Save` per group and one reset for everything, as in the menu, proposed by
      Claude
    - **Realized by:** SpecDD /src/websetup/websetup.sdd, SpecDD /src/settings/settings.sdd, SpecDD /src/src.sdd
    - **Verified by:** `AC-26`, `AC-27`

- **FR-24 - MUST:** Every setting, existing or added later, can be changed in all three places: the settings file on the
  microSD card (`DEC-6`), the menu on the device (`FR-18`) and the phone page (`FR-23`). The only exceptions are the
  Dexcom username, password and region, which are only in the settings file (`DEC-20`).
    - **Source:** ISSUE-29; owner decisions, 2026-12-27 (the credentials and the region stay on the card)
    - **Realized by:** SpecDD /dexcom-friend.sdd, SpecDD /src/settings/settings.sdd, SpecDD /src/menu/menu.sdd,
      SpecDD /src/websetup/websetup.sdd
    - **Verified by:** `AC-28`, `AC-29`

- **FR-25 - MUST:** The owner can choose a skin that decorates the screen: none, the default, or Christmas, with which a few
  snowflakes fall over the picture. The snowflakes never cover the glucose value or the trend, and they are left out where
  a phone has to scan the QR code (`FR-21`). The setting is changed like all others (`FR-24`) and applies at once.
    - **Source:** ISSUE-25; owner decisions, 2026-12-28 (falling, over everything but the value, not on the QR page);
      ASSUMPTION: number, size and colour of the snowflakes, proposed by Claude
    - **Realized by:** SpecDD /src/display/display.sdd, SpecDD /src/settings/settings.sdd, SpecDD /src/menu/menu.sdd,
      SpecDD /src/websetup/websetup.sdd
    - **Verified by:** `AC-31`

## Quality Requirements

- **NFR-1 - MUST:** The device runs unattended indefinitely and restarts itself through a watchdog after a hang.
    - **Source:** owner confirmation, 2026-12-25 (the device is always on; endurance proven by a 7-day test)
    - **Realized by:** SpecDD /dexcom-friend.sdd
    - **Verified by:** `AC-8`
- **NFR-2 - MUST:** Passwords never appear in source code, version control, serial output, on the screen or on the setup
  page. There are two exceptions on the screen: the random password of the temporary access point while setup is open
  (`DEC-21`), and the last typed character of a Wi-Fi password while it is typed in the menu (`DEC-23`).
    - **Source:** owner confirmation, 2026-12-25 (the publisher account gives access to health data); owner decision,
      2026-12-27 (access point password on the screen; last typed character)
    - **Realized by:** SpecDD /dexcom-friend.sdd, SpecDD /src/dexcom/dexcom.sdd, SpecDD /src/settings/settings.sdd,
      SpecDD /src/websetup/websetup.sdd, SpecDD /src/menu/menu.sdd
    - **Verified by:** `AC-9`

## Architecture

```text
Dexcom Share  <--HTTPS-->  dexcom  --reading or error-->  main loop  -->  display
                             |                              |
                           wifi                          settings
```

- **main:** starts the parts in order (display, settings, Wi-Fi, Dexcom Share) and passes data between them.
- **glucose:** defines a reading, its trend, units and age. It depends on no other part.
- **dexcom:** logs in, fetches readings and reports failures.
- **wifi:** keeps the network connection up and reports its state.
- **websetup:** runs the temporary access point and the setup page, checks what is entered there, and has wifi test new
  networks. Main stores and applies the changes.
- **settings:** reads the configuration file from the microSD card, reports problems with it, and stores settings
  changed and Wi-Fi networks added on the device.
- **menu:** decides what the configuration menu shows and what a touch in it does. The display draws it; main stores
  the changes.
- **display:** draws readings and status messages and handles touch. It never fetches data itself.
- **timezone:** turns a POSIX TZ string into the UTC offset at a given time. It depends on no other part.
- **sound:** plays the low and the high beep; main starts them when the display reports a reminder as due for a sound.
- **orientation:** reads the motion sensor and chooses the screen rotation; main passes it to the display.

Readings are stored internally in mg/dL with a UTC timestamp. Conversion to mmol/L happens for display. Judging a
reading's age needs the correct time, so the device needs a trusted clock before it shows a value as current. It gets the time
over NTP (`DEC-7`).

## Design Decisions

- **DEC-1 - Use the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2**
    - **Decision:** The firmware targets this board only.
    - **Consequences:** It uses the CO5300 display and CST820 touch chips. Code for the V1 board does not work on it.
    - **Reasons:** the AMOLED screen has high contrast and true black, so it is readable across a room and dark enough
      for a bedroom; the board is small enough for a desk or bedside table and looks like a finished device; it is
      affordable and easy to buy (owner, 2026-12-25).
    - **Source:** user instruction, 2026-12-18; reasons from the owner, 2026-12-25
- **DEC-2 - Read from Dexcom Share directly on the device**
    - **Context:** Readings can come from Dexcom Share, the official API, a Nightscout server or the sensor's Bluetooth.
    - **Decision:** The device talks to Dexcom Share itself.
    - **Alternatives:** The official API is delayed by up to an hour. Nightscout needs a server. Bluetooth depends on the
      sensor model.
    - **Consequences:** No server is needed, but the interface is unofficial and can break without notice.
    - **Source:** user instruction, 2026-12-18 (Dexcom Share); owner confirmation, 2026-12-25 (direct access, without a server)
- **DEC-3 - Write a new client instead of adopting an existing project**
    - **Context:** The owner expects existing Dexcom libraries to have parts that do not work well.
    - **Decision:** dexcom-friend gets its own Dexcom Share client. Existing projects serve as references.
    - **Consequences:** More work, but failures and recovery can be designed for this device.
    - **Weaknesses to avoid** (owner, 2026-12-25):
        - an old value that looks current (`FR-4`);
        - needing a manual restart after a session expiry, network loss or hang (`FR-3`, `NFR-1`);
        - hard-coded or logged passwords, and TLS without certificate checks (`NFR-2`, SpecDD /src/dexcom/dexcom.sdd);
        - missing or vague error messages, and login retry loops that can lock the account (`glucose-viewing#BR-3`,
          SpecDD /src/dexcom/dexcom.sdd).
    - **Source:** user instruction, 2026-12-18; weaknesses confirmed by the owner, 2026-12-25
- **DEC-4 - Build with the Arduino framework, PlatformIO and pioarduino**
    - **Context:** The owner works in CLion. The display library needs a recent Arduino core for the ESP32.
    - **Decision:** PlatformIO builds the firmware, using the community pioarduino platform.
    - **Alternatives:** Arduino IDE, used for the first test; the standard `espressif32` platform, whose core is older;
      ESP-IDF without Arduino.
    - **Consequences:** The build depends on a community project. `platformio.ini` pins pioarduino to release
      `55.03.313` (Arduino core 3.3.13), so the platform only changes when the owner updates it. Core 4.0 is not used
      yet (owner, 2026-12-25).
    - **Source:** SpecDD /dexcom-friend.sdd; current configuration in `platformio.ini`
- **DEC-5 - Draw with GFX Library for Arduino**
    - **Decision:** The display is driven by this library, pinned to version 1.7.0.
    - **Consequences:** It supports the CO5300, and the owner confirmed that the hello world built with it works on the
      board. Touch needs a separate library (`DEC-8`).
    - **Source:** current configuration in `platformio.ini`
- **DEC-6 - Keep settings on a microSD card**
    - **Decision:** All settings, including passwords, are kept on the microSD card in the device. The exceptions are
      the settings changed on the device (`FR-18`, `FR-23`, `DEC-19`) and added Wi-Fi networks (`FR-20`, `DEC-22`).
    - **Alternatives:** The chip's internal non-volatile storage needs no card, but can only be edited through the
      device. A split keeps passwords inside and everything else on the card.
    - **Consequences:** Settings are easy to edit on a computer. The device needs a card to run. Anyone who removes the
      card can read the Wi-Fi and Dexcom passwords, which are stored unencrypted.
    - **Format:** a read-only `key=value` text file, `/dexcom-friend.cfg`, edited on a computer. Details are in SpecDD /src/settings/settings.sdd.
    - **Source:** owner decision, 2026-12-25; ISSUE-20, ISSUE-22 and ISSUE-23 (settings changed on the device)
- **DEC-7 - Get the time over NTP from `pool.ntp.org`**
    - **Context:** A reading's age is the current time minus the reading's timestamp. The ESP32 has no battery-backed
      clock, so it must get the time after every power-up.
    - **Decision:** After Wi-Fi connects, the device syncs its clock over NTP from `pool.ntp.org` and repeats the sync
      at least every 6 hours. Until the first sync succeeds, no reading is shown as current.
    - **Alternatives:** A configurable NTP server; the `Date` header of Dexcom's HTTPS replies, which needs no extra
      connection but is less precise.
    - **Consequences:** A second outgoing connection, which carries no glucose data or credentials, so
      `glucose-viewing#CON-2` still holds.
    - **Source:** owner decision, 2026-12-25
- **DEC-8 - Drive the CST820 touch chip with SensorLib**
    - **Decision:** Touch uses `lewisxhe/SensorLib`, pinned to version 0.5.2, through its `TouchDrvCST.hpp` driver.
    - **Alternatives:** A minimal own driver, which only detects taps; Waveshare's `Arduino_DriveBus`, which their
      examples use but which is not in the PlatformIO registry and would have to be copied into `lib/`.
    - **Consequences:** SensorLib lists the CST820 as supported, but it has not been tested on this board yet.
    - **Source:** owner decision, 2026-12-25
- **DEC-9 - Spread AMOLED wear by swapping screen halves and drifting the picture**
    - **Context:** The device is always on. The band zones of the graph are wide stripes and the value, lines and labels
      sit on fixed pixels, so the panel would age unevenly (ISSUE-10).
    - **Decision:** The value half and the graph half swap places every hour, so each row spends half the time under
      each. On top of that, every screen drifts within ±4 px, 1 px per minute, so thin lines and text edges are
      spread over neighbouring pixels.
    - **Alternatives:** Only a ±4 px drift, which leaves the inside of the zone stripes on the same rows; swapping
      with the graph taller than half the screen, which keeps the middle rows tinted in both layouts; swapping at each
      new reading, which keeps the screen changing.
    - **Consequences:** The graph is a little shorter than before, and the status line moves from the bottom of the
      screen into the value half. The layout jumps once an hour. All content keeps at least 4 px from the panel edges.
    - **Source:** owner decisions, 2026-12-25
- **DEC-10 - Detect swipes from touch coordinates and judge every touch when it lifts**
    - **Context:** A tap steps the brightness (`FR-7`) and a swipe switches the graph window (`FR-10`), so the two must
      be told apart. The CST820 has a gesture register, but SensorLib 0.5.2 does not expose it.
    - **Decision:** The firmware records where a touch starts and where it was last seen, and decides when the finger
      lifts: at least 60 px horizontal movement, more than the vertical movement, is a swipe; anything else is a tap.
    - **Alternatives:** Reading the chip's gesture register directly, which bypasses the driver and has not been tried
      on this board; acting on a tap at touch-down, which would also step the brightness at the start of every swipe.
    - **Consequences:** A tap takes effect on lift instead of touch-down. Swipe detection builds and is tested on the
      host. The 60 px threshold still needs checking on the board.
    - **Source:** ISSUE-14; owner decision, 2026-12-26 (taps judged on lift); SensorLib 0.5.2 `TouchDrvCST816` reads
      only the point count and coordinates

- **DEC-11 - Choose among several Wi-Fi networks by scanning**
    - **Decision:** The settings file lists up to 5 networks: `wifi_ssid` / `wifi_password` as network 1 and
      `wifi_ssid_N` / `wifi_password_N` for N from 2 to 5, with gaps allowed. Added networks (`FR-20`) follow them. Each connection attempt scans without
      blocking and joins the strongest configured network, skipping the one the previous attempt used when another is
      visible. When the scan sees none of them, for example hidden networks, the networks are tried in listed order. A
      new attempt starts at least every 30 seconds while disconnected. Once connected, the device stays on that network.
      The status shows the network name and the last failure reason with the network it happened on.
    - **Alternatives:** Trying the networks only in listed order, which needs no scan but waits 30 seconds for each
      unreachable network; the core's `WiFiMulti`, whose scan blocks the main loop for several seconds; moving back to
      a stronger or preferred network while connected, which drops the connection while switching; no limit on the
      number of networks.
    - **Consequences:** Existing settings files keep working unchanged. With hidden networks only, finding the right
      one can take up to 30 seconds per configured network.
    - **Source:** owner decision, 2026-12-26 (GitHub issue #12)

- **DEC-12 - Take local time from the Dexcom readings, with an optional time zone setting**
    - **Context:** NTP gives UTC only. The clock (`FR-12`), and later the night hours of ISSUE-15, need local time with
      daylight saving time.
    - **Decision:** Each reading's `DT` field carries the UTC offset where it was taken, for example
      `Date(1691455258000+0100)`. The device uses the offset of the newest reading that has one. An optional `timezone`
      key in the settings file, a POSIX TZ string such as `CET-1CEST,M3.5.0,M10.5.0/3`, overrides it. The firmware
      evaluates TZ strings itself, without the C library's global time zone state.
    - **Alternatives:** A required `timezone` key, which would break existing settings files; an IP geolocation
      service, which adds a third outgoing connection that reveals the device's location, depends on a free service
      and returns zone names that need a rules table; the DHCP time zone options, which home routers rarely send.
    - **Consequences:** No setting and no extra connection is needed, and daylight saving time changes take effect
      with the next reading. Local time is unknown until the first reading arrives. It follows the wearer's phone, so
      it is wrong for a device left at home while the wearer travels, unless `timezone` is set.
      The `DT` offset of real readings matched the wearer's local time on the board (`+60` minutes, Central
      European winter time, 2026-12-26). That it follows the change to summer time has not been seen yet.
    - **Source:** owner decision, 2026-12-26 (ISSUE-16); owner check on the board, 2026-12-26

- **DEC-13 - Count only daytime toward the idle timeout, and turn the display back on at night**
    - **Context:** `FR-13` turns the display off when nobody is looking, but the device is also a bedside display that
      must be on at night.
    - **Decision:** The device adds up the daytime that passes after the last touch, measured with wrap-safe
      `millis()` differences. Night and unknown local time do not add to it. When it reaches the timeout, the display
      turns off and remembers its level. Night start or a touch brings that level back, and the count starts again.
      A display turned off by tapping is not touched by any of this.
    - **Alternatives:** Plain time since the last touch, which would turn the display off in the early morning after
      an untouched night; staying off at night until touched, which leaves the bedside display dark when the owner
      comes back in the evening; fixed night hours, which suit only one sleep pattern.
    - **Consequences:** After an untouched night, the display turns off around the middle of the day. Before the first
      reading, without a `timezone` setting, the display never turns off by itself.
    - **Source:** ISSUE-15; owner decisions, 2026-12-26

- **DEC-14 - Turn the picture only between 0° and 180°, decided from gravity with a hold time**
    - **Context:** `FR-14`. The panel is 368 × 448 and the layout of the halves (`DEC-9`) is built for portrait.
    - **Decision:** Only upright and upside down are supported. The picture is drawn as before and turned by 180° in
      the frame buffer before it is sent, and touch coordinates are mirrored on both axes. A position counts when
      gravity along the picture's vertical axis is at least 0.5 g, about 30° from flat, and larger than along the
      horizontal axis; the gap between +0.5 g and -0.5 g keeps the two rotations apart. A new rotation is taken once
      it has been seen for 1.5 s without a break; the first position after startup is taken at once. The sensor and
      this choice are their own part, `orientation`.
    - **Alternatives:** Also 90° and 270°, which needs a second, landscape layout, since two halves of 184 px do not
      fit the value stack; the panel's own rotation command, which is untested on the CO5300 over QSPI; a shorter or
      longer hold.
    - **Consequences:** The half swap and the drift go on unchanged, so burn-in protection is not affected. On a long
      edge the picture stays as it was, sideways.
    - **Source:** ISSUE-17; owner decisions, 2026-12-26

- **DEC-15 - Derive reminders from the reading history**
    - **Context:** `FR-16` needs to know how long the value has been out of range, also right after a restart, and must
      not count time without readings.
    - **Decision:** The time runs from the first to the newest of the consecutive out-of-range readings in the 6-hour
      history, by their own timestamps. One reading back in range, or more than 15 minutes between two readings, ends
      the run. A run that outgrows the history keeps its known start. Limits go up to 300 minutes, so that a run in the
      history alone can reach them.
    - **Alternatives:** A timer started when a threshold is crossed, which forgets everything at a restart and counts
      outages; reporting long flat lines as a possible sensor problem, which cannot be told from a steady night;
      reminding only when the value is also flat, which misses a slowly wandering high.
    - **Consequences:** An outage filled in by the next fetch does not interrupt a run. After a restart, a run longer
      than 6 hours is shown shorter than it was. A value hovering around a threshold may never trigger a reminder.
    - **Source:** ISSUE-13; owner decisions, 2026-12-26 (triggers and snooze); ASSUMPTION: the 15-minute gap follows the
      staleness limit in `FR-4`

- **DEC-16 - Beep every minute until a reminder is answered**
    - **Context:** `FR-17`. A single beep is easily missed. `glucose-viewing#CON-1` says the device is not an alarm.
    - **Decision:** The sound accompanies a reminder of a long high or low, never a single value, and repeats every
      minute without an answer. Each beep is three tones of 400 ms, at 600 Hz or 2000 Hz, with silent pauses of 264 ms
      (66% of the tone length), 1728 ms in total. They are played with the Arduino core's I2S driver from their own
      task. The codec plays them at -12 dB for quiet, 0 dB for normal or about +12 dB for loud.
    - **Alternatives:** One beep per reminder; a single tone per beep, used until 2026-12-27, which was easy to miss;
      treating no answer as a snooze; an audio library, which plain tones do not need; a fixed 0 dB, used until
      2026-12-27; a fourth volume at -24 dB; five volumes in dB up to +24 dB.
    - **Consequences:** The device behaves like an alarm for long highs and lows, but `CON-1` still holds: it depends
      on Wi-Fi and an unofficial interface, so the Dexcom app's alarms stay necessary. A long high at night beeps
      until answered. There is no separate mute: a limit of 0, or the reminder switch in the menu (`FR-18`), turns off
      both the text and the beep. The tones are almost full scale at 0 dB, so loud clips them and sounds harsher.
    - **Source:** owner decisions, 2026-12-26 and 2026-12-27 (a switch instead of a mute); ISSUE-11; frequencies and length proposed by Claude and checked by
      the owner on the board, 2026-12-26; three tones with pauses: ISSUE-26; volumes: ISSUE-27

- **DEC-17 - Answer reminders with two buttons in the graph half**
    - **Context:** `FR-16` needs two different answers, and a tap already steps the brightness (`FR-7`).
    - **Decision:** `Snooze` and `Ignore` take the graph's place while a reminder is shown, each about 13 x 8 mm.
    - **Alternatives:** Buttons below the reminder text, where only about 3 mm of height is left; one tap to snooze
      and a long press to ignore, which cannot be seen on the screen.
    - **Consequences:** The graph is hidden until the reminder is answered or ends. An ignore is forgotten at a restart.
    - **Source:** owner decisions, 2026-12-26

- **DEC-18 - Detect a second finger from the CST820's raw registers**
    - **Context:** `FR-18`. Taps and swipes are taken. SensorLib 0.5.2 supports one finger on this chip, and the chip
      reports a point count of 1 even with two fingers.
    - **Decision:** The firmware reads registers `0x09` to `0x0C` itself, next to the driver. They hold the second
      finger's coordinates and are all `0xFF` without one. One sighting during a touch makes it a two-finger touch.
    - **Alternatives:** A long press, a double tap or a vertical swipe with one finger, which the driver supports but
      which are easier to make by accident or delay the reaction to a tap.
    - **Consequences:** It relies on undocumented behaviour of the chip. The second finger appears up to about 20 ms
      after the first and drops out now and then during a hold, so a single reading is not enough to rule it out.
    - **Source:** ISSUE-20; test on the board, 2026-12-26 (seen in 7 of 7 two-finger touches and in none of 3
      one-finger taps)

- **DEC-19 - Keep settings changed on the device in the chip's non-volatile storage**
    - **Context:** `FR-19`. The settings file stays read-only, so that a fault cannot damage the file with the
      passwords.
    - **Decision:** Each group of the menu (`FR-18`) is written to NVS as one record with a format version and the
      values the file gave for that group at that time; the record of the thresholds also has the unit. If the file's
      values differ from that record at startup, the file was edited later: it wins and the group's record is cleared.
    - **Alternatives:** Writing the changes back to the file; saved settings that win until a reset, after which an
      edit of the file would seem to have no effect; one record for all settings, which any edit of the file would drop;
      one record per setting, which could combine thresholds or night hours into an invalid set.
    - **Consequences:** Editing one setting in the file drops the saved ones of its group, for example all four
      thresholds. The other groups are kept.
    - **Source:** ISSUE-20; ISSUE-22; owner decision, 2026-12-26 (a newer edit of the file wins); ASSUMPTION: one record
      per group, proposed by Claude

- **DEC-20 - Keep only the Dexcom credentials and region out of the menu and the phone page**
    - **Context:** `FR-24` puts every setting in the settings file, the menu and the phone page. Changing the Dexcom
      username and password on the device would mean storing them in the chip.
    - **Decision:** The Dexcom username, password and region stay in the settings file only. All other settings can be changed in
      all three places.
    - **Alternatives:** Storing them unencrypted in the chip, like added Wi-Fi networks (`DEC-22`); storing them encrypted,
      which can need permanent changes to the chip. Until ISSUE-29, the unit and the time zone were also only
      in the file. For a short time after it, the region could be changed in all three places.
    - **Consequences:** Changing them needs a computer and a restart. The device keeps needing the card with a valid
      settings file, because it cannot log in without them.
    - **Source:** ISSUE-29; owner decisions, 2026-12-27

- **DEC-21 - Set up Wi-Fi and change settings on a phone page over a temporary access point**
    - **Context:** `FR-20`, `FR-23`. A password has to be typed somewhere, and the setup channel carries it.
    - **Decision:** The device opens a WPA2 access point with a new random name suffix and password each time and shows
      them as a QR code and as text. Its DNS server and redirects make the phone open the page by itself; the address
      `http://10.77.7.1` is shown as well. Only clients of the access point can reach the page. The page uses ESP-IDF's
      HTTP server, which runs in its own task. While setup is open the device makes no connection attempts of its own,
      because the radio has one channel and each attempt would drop the phone. `Phone setup` in the menu leads straight to
      the access point.
    - **Alternatives:** Closing 10 seconds
      after a successful test, which would interrupt changing other settings; only the menu's text editor (`DEC-23`), which is slow for long passwords; Bluetooth with Improv, which Safari on the iPhone
      does not support; the Arduino core's `WebServer`, which can block the main loop for several seconds; the usual
      address `192.168.4.1`, which collides with home networks such as those of eero routers.
    - **Consequences:** The page is plain HTTP inside the encrypted Wi-Fi link, and whoever sees the screen can join.
      The phone may drop off briefly during a test, so the screen shows the result too. After a failed test the device
      stays offline until setup closes. Networks with a browser login of their own cannot be used.
    - **Source:** ISSUE-23; ISSUE-24; owner decisions, 2026-12-27 (phone page, opened directly, stays open); ASSUMPTION: the details, proposed by Claude

- **DEC-22 - Keep added Wi-Fi networks in the chip's non-volatile storage**
    - **Context:** `FR-22`. Until now no password was stored in the chip, and the settings file is read-only (`DEC-19`).
    - **Decision:** Added networks with their passwords are written to NVS as one record, apart from the menu's settings.
      The Dexcom credentials stay on the microSD card only.
    - **Alternatives:** A second file on the microSD card, where a power loss during a write could damage the file system
      that also holds the settings file.
    - **Consequences:** The Wi-Fi passwords are unencrypted in the chip, as they are on the card. They stay in the device
      when the card is removed, so the owner should forget them before giving the device away.
    - **Source:** ISSUE-23; owner decision, 2026-12-27

- **DEC-23 - Type text on the device with two taps on large keys**
    - **Context:** `FR-24` needs Wi-Fi names and passwords and POSIX time zones to be typed on a screen about 29 mm wide.
    - **Decision:** A key about 9 mm wide stands for a group of characters, such as `abc`. A tap on it shows its characters
      as keys of the same size, and a second tap types one. Digits take one tap. Passwords are masked except for the last
      typed character. Visible networks and common time zones are chosen from lists, so typing is rarely needed.
    - **Alternatives:** A full QWERTY keyboard, one tap per character but with keys about 3 mm wide; choosing each character
      with minus and plus, which is slow.
    - **Consequences:** A letter takes two taps, and a change to capitals or symbols one more. Whoever watches the screen
      can read a password as it is typed.
    - **Source:** ISSUE-29; owner decision, 2026-12-27

- **DEC-24 - Convert the thresholds when the unit changes on the device**
    - **Context:** `FR-18`, `FR-23`. Thresholds are kept in the chosen unit (`FR-5`).
    - **Decision:** They are converted and rounded to a whole mg/dL or to 0,1 mmol/L, and stored with the unit as one
      record. On the phone page, thresholds saved together with a new unit are read in the old one and then converted.
      A changed unit in the settings file still takes the thresholds of the file (`FR-19`).
    - **Alternatives:** The defaults of the new unit, which would lose the owner's limits.
    - **Consequences:** Changing the unit back can leave a threshold slightly different from before.
    - **Source:** ISSUE-29; owner decision, 2026-12-27; ASSUMPTION: the order on the phone page, proposed by Claude

- **DEC-25 - Let snowflakes fall five times a second over an unchanged picture**
    - **Context:** `FR-25`. The screen is otherwise redrawn only when something on it changes, and anything that stands
      still ages the panel unevenly (`DEC-9`).
    - **Decision:** Snowflakes move 5 times per second. Each time they are drawn into the finished frame, the frame is sent,
      and the pixels under them are put back, so the screen itself is not drawn again. They fade out around the value and
      the trend arrow.
    - **Alternatives:** One step per second, which looks jerky; snowflakes that only follow the drift, which protects the
      panel least; snowflakes behind all content; snowflakes over everything, which could hide part of a digit; a second
      frame buffer.
    - **Consequences:** With the skin on, the whole frame is sent 5 times per second, which takes time from the main loop
      and more power. A snowflake can cover a graph dot or a letter for a moment.
    - **Source:** ISSUE-25; owner decisions, 2026-12-28 (motion, overlap); ASSUMPTION: the fading and the way of drawing,
      proposed by Claude

## SpecDD Realization

- `SpecDD /dexcom-friend.sdd`: project-wide rules, build configuration and credential handling.
- `SpecDD /src/src.sdd`: startup order and boundaries between the parts.
- `SpecDD /src/glucose/glucose.sdd`: reading, trend, unit and age.
- `SpecDD /src/dexcom/dexcom.sdd`: Dexcom Share login, fetching, recovery and errors.
- `SpecDD /src/wifi/wifi.sdd`: network choice, connection and reconnection.
- `SpecDD /src/websetup/websetup.sdd`: the temporary access point and the setup page for networks and
  settings.
- `SpecDD /src/settings/settings.sdd`: the settings file on the microSD card, and settings and Wi-Fi networks stored on
  the device.
- `SpecDD /src/menu/menu.sdd`: pages and buttons of the configuration menu.
- `SpecDD /src/timezone/timezone.sdd`: POSIX TZ strings and the UTC offset they give.
- `SpecDD /src/display/display.sdd`: glucose screen, status messages and touch.
- `SpecDD /src/sound/sound.sdd`: speaker and beeps.
- `SpecDD /src/orientation/orientation.sdd`: motion sensor and the choice of screen rotation.

## Acceptance Criteria

- **AC-1:** With valid credentials and the right region, the device shows the same latest reading as the Dexcom app.
- **AC-2:** Over one hour of normal operation, each new reading appears without user action.
- **AC-3:** After the Wi-Fi is switched off for 2 minutes and back on, readings resume without a restart.
- **AC-4:** With no new data, the value is replaced by "no recent data" once the last reading is over 15 minutes old.
- **AC-5:** Test readings in each of the five bands appear in five distinct colours.
- **AC-6:** A changed setting is still in effect after a power cycle, without re-flashing.
- **AC-7:** Repeated taps step through every brightness level, then turn the display off, and the next tap turns it
  back on.
- **AC-8:** A deliberately caused hang leads to an automatic restart. Over 7 days of unattended operation, new readings
  keep appearing and no manual restart is needed.
- **AC-9:** A search of the source, repository and serial output finds no password, and the screen never shows one.
- **AC-10:** After 3 hours of normal operation the graph shows about 36 dots matching the Dexcom app's 3-hour graph, and
  a reading missed during a Wi-Fi outage reappears after the next successful fetch. After 6 hours, the 6-hour window
  shows about 72 dots.
- **AC-11:** Over two hours of operation, the value half and the graph half swap places after each hour, and the
  picture moves 1 px at a time without any content being cut off at the panel edges.
- **AC-12:** After power-up the graph is labelled `3H`. Swiping left shows `6H`, a further left swipe changes nothing,
  and swiping right twice shows `3H` then `1H`. None of these swipes changes the brightness, and a tap still steps it.
- **AC-13:** With two networks configured, switching off the one in use makes the device connect to the other within
  about 1 minute, and readings resume without a restart.
- **AC-14:** Without a `timezone` setting, the clock shows the same time as the wearer's phone once the first reading
  has arrived, and `--:--` before that. It moves on every minute while no new reading arrives. With `timezone` set to
  another zone, the clock shows that zone's time instead.
- **AC-15:** With `idle_off_hours=1` and night hours that do not cover the test, the display turns off about an hour
  after the last touch, and the next tap brings back the earlier brightness. When `night_start` is then reached, a
  display turned off by the timeout turns back on, and one turned off by tapping stays off.

- **AC-16:** With `rotation=auto`, turning the device upside down and holding it there turns the picture after
  about 1.5 s, and a swipe to the left as seen by the viewer still selects the longer window. Tipping it over for
  under a second, or laying it flat, leaves the picture as it was. With `rotation=180` the picture is upside down
  whatever the position.
- **AC-17:** With the Wi-Fi switched off, the next attempt to fetch replaces the trend arrow with a no-entry sign that
  blinks evenly, while the value stays steady in the same colour and place. After the Wi-Fi is back, the next new
  reading brings the arrow back. If no reading arrives, the sign disappears together with the value (`AC-4`).
- **AC-18:** With `high_reminder_minutes=10` and `high` set below the current value, `High for 10 min` or longer and two
  buttons appear within about 15 minutes unless the trend points down. `Snooze` brings the graph back without changing
  the brightness, and the reminder returns about 30 minutes later. After `Ignore` it does not return.
- **AC-19:** While the reminder of `AC-18` is shown, a beep of three high tones sounds every minute, also with the
  display off, and stops when a button is pressed. With `low_reminder_minutes=10` and `low` set above the current
  value, beeps of three clearly lower tones sound.
- **AC-20:** Two fingers on the glucose screen open the menu. Setting `High` below the current value and saving it
  changes the value's colour and the graph's line as soon as the menu is closed. Cancelling, or leaving the menu
  untouched for 60 s, changes nothing. Ordinary taps and swipes never open the menu.
- **AC-21:** A saved threshold is still in effect after a power cycle. After `Reset` and its confirmation, or after a
  threshold is edited in the settings file and the device restarted, the values of the file are in effect. With a
  threshold and a night time saved, editing `night_start` in the file and restarting keeps the saved threshold.
- **AC-22:** While the reminder of `AC-18` is shown and beeping, switching reminders off in the menu ends the reminder
  and the beeps, and switching them on again brings it back with the same limit. Saving another rotation turns the
  picture at once, and saving another brightness changes the screen at once.
- **AC-23:** On an iPhone and an Android phone, scanning the QR code joins the access point and the setup page opens by
  itself or at the shown address. A wrong password is reported on the screen and nothing is saved. With the right one
  the device reports the connection and readings go on, while the page stays open. `Finish` closes the access point.
- **AC-24:** With the Wi-Fi out of reach for over a minute, the status text points to the menu. An added network is still
  used after a power cycle, and is gone after it is forgotten on the phone page. `Reset` names the added networks and forgets
  all of them, while those of the settings file are still used.
- **AC-25:** With a settings file without Wi-Fi keys and no added network, the device opens the phone setup at startup.
- **AC-26:** In one phone setup, saving a threshold, switching reminders off, saving another brightness and rotation, and
  saving a night time each apply at once and are still in effect after a power cycle. The page stays open until `Finish`
  or `Close` is tapped, or for 10 minutes without use.
- **AC-27:** With `Low` above `High`, or equal night times, the page says what is wrong and nothing changes. `Reset` on the
  page names the changed groups and the added networks. After it, the values of the settings file are in effect and only
  its networks are known.

- **AC-28:** The unit, the time zone and the reminder switch can each be changed in the settings file,
  in the menu and on the phone page. A change on the device applies at once and is still in effect after a power cycle.
  After a change of the unit in the menu, the value, the graph and the thresholds are in the new unit. The Dexcom
  username, password and region are neither in the menu nor on the page.
- **AC-29:** In the menu, a visible network can be chosen, its password typed, and the device connects and saves it. With a
  wrong password the reason is shown and nothing is saved. The network can be forgotten in the menu.
- **AC-30:** `reminder_volume` in the settings file, `Volume` in the menu and `Volume` on the phone page each change how
  loud the beeps are. The three volumes are clearly different. A volume saved in the menu or on the page is heard at once
  and is still in effect after a power cycle.
- **AC-31:** `skin=christmas` in the settings file, `Skin` in the menu and `Skin` on the phone page each make snowflakes fall
  evenly over the glucose screen and the menu, in either rotation, and `none` removes them at once. The value and the
  arrow are never covered, the QR code page has no snowflakes, and taps and swipes work as before.

## Risks

- **Dexcom changes or blocks the unofficial interface.** The device then shows an error instead of a value, and the client
  needs an update.
- **Login errors are ambiguous.** Dexcom can report a wrong region or a missing follower as a wrong password, so the
  message must mention all three.
- **Repeated failed logins could lock the wearer's account.** The client must wait between attempts.
- **The microSD card holds the passwords unencrypted.** A lost or borrowed card exposes the wearer's Dexcom account and
  the Wi-Fi password.
- **The chip holds the passwords of added Wi-Fi networks unencrypted.** Someone with the device and a USB cable can read
  them out.

## Open Issues

None as of 2026-12-25.
