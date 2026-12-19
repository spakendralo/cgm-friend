# Solution Design: dexcom-friend

## Objective

Show the wearer's live glucose reading on a small, always-on AMOLED device that fetches it directly from Dexcom Share
over Wi-Fi.

## Basis of This Draft

The owner chose the board, Dexcom Share, the IDE and a separately built version of this kind of device. Claude proposed
the remaining behavior and numbers. Proposed items carry `ASSUMPTION` in their source and need the owner's confirmation.

## Scope

This Solution covers the firmware on one device: settings, Wi-Fi, Dexcom Share access and the display.

Possible later additions, not part of this design: a three-hour graph, sound alerts, battery operation and Nightscout as
a second data source.

## Current State

As of 2026-12-19, the firmware only starts the display and shows the project name with a running counter. It builds, but
has not been confirmed on the board. Settings, Wi-Fi, Dexcom Share and the glucose screen are not implemented. Everything
below describes the target state.

## Applicable Domain Requirements

- `glucose-viewing#BR-1`: the glucose screen shows value, trend and age.
- `glucose-viewing#BR-2`: the device applies the staleness limit in `FR-4`.
- `glucose-viewing#BR-3`: connection and login failures reach the screen as readable messages.
- `glucose-viewing#BR-4`: the unit is a stored setting and is drawn with the value.
- `glucose-viewing#CON-1`: first-time setup includes the notice.
- `glucose-viewing#CON-2`: the device connects only to the configured Dexcom region, without a server in between.

## Functional Requirements

- **FR-1 - MUST:** The device logs in to Dexcom Share with the publisher account in a configurable region: US, outside
  US or Japan.
    - **Source:** user instruction, 2026-12-18 (Dexcom Share); ASSUMPTION: login and region handling follow pydexcom
    - **Realized by:** SpecDD /src/dexcom/dexcom.sdd
    - **Verified by:** `AC-1`
- **FR-2 - MUST:** The device fetches a new reading about every 5 minutes, timed from the previous reading's timestamp.
    - **Source:** glucose-viewing#BR-1; ASSUMPTION: the sensor produces a reading every 5 minutes
    - **Realized by:** SpecDD /src/dexcom/dexcom.sdd
    - **Verified by:** `AC-2`
- **FR-3 - MUST:** The device recovers from an expired session or a lost network without user action.
    - **Source:** ASSUMPTION: an unattended display must recover on its own
    - **Realized by:** SpecDD /src/dexcom/dexcom.sdd, SpecDD /src/wifi/wifi.sdd
    - **Verified by:** `AC-3`
- **FR-4 - MUST:** A reading older than 15 minutes is treated as stale and replaced by a "no recent data" state.
    - **Source:** glucose-viewing#BR-2; ASSUMPTION: 15 minutes, or about three missed readings, is the right limit
    - **Realized by:** SpecDD /src/display/display.sdd
    - **Verified by:** `AC-4`
- **FR-5 - MUST:** The value is coloured as low, in range or high, using configurable thresholds.
    - **Source:** ASSUMPTION: colour lets the viewer judge the value faster
    - **Realized by:** SpecDD /src/display/display.sdd, SpecDD /src/settings/settings.sdd
    - **Verified by:** `AC-5`
- **FR-6 - MUST:** The owner can change settings without re-flashing, and they survive a restart.
    - **Source:** ASSUMPTION: passwords and networks change during the device's life
    - **Realized by:** SpecDD /src/settings/settings.sdd
    - **Verified by:** `AC-6`
- **FR-7 - MUST:** Touching the screen changes the brightness or wakes the display.
    - **Source:** ASSUMPTION: a bedside device needs dimming
    - **Realized by:** SpecDD /src/display/display.sdd
    - **Verified by:** `AC-7`

## Quality Requirements

- **NFR-1 - MUST:** The device runs unattended for days and restarts itself after a hang.
    - **Source:** ASSUMPTION: the device is always on; the exact duration is `TBD`
    - **Realized by:** SpecDD /dexcom-friend.sdd
    - **Verified by:** `AC-8`
- **NFR-2 - MUST:** Passwords never appear in source code, version control, serial output or on the screen.
    - **Source:** ASSUMPTION: the publisher account gives access to health data
    - **Realized by:** SpecDD /dexcom-friend.sdd, SpecDD /src/dexcom/dexcom.sdd, SpecDD /src/settings/settings.sdd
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
- **settings:** stores the configuration and runs the setup flow.
- **display:** draws readings and status messages and handles touch. It never fetches data itself.

Readings are stored internally in mg/dL with a UTC timestamp. Conversion to mmol/L happens for display. Judging a
reading's age needs the correct time, so the device needs a trusted clock before it shows a value as current. How it gets
the time is an Open Issue.

## Design Decisions

- **DEC-1 - Use the Waveshare ESP32-S3-Touch-AMOLED-1.8 V2**
    - **Decision:** The firmware targets this board only.
    - **Consequences:** It uses the CO5300 display and CST820 touch chips. Code for the V1 board does not work on it.
    - **Source:** user instruction, 2026-12-18. The owner's reason is `TBD`.
- **DEC-2 - Read from Dexcom Share directly on the device**
    - **Context:** Readings can come from Dexcom Share, the official API, a Nightscout server or the sensor's Bluetooth.
    - **Decision:** The device talks to Dexcom Share itself.
    - **Alternatives:** The official API is delayed by up to an hour. Nightscout needs a server. Bluetooth depends on the
      sensor model.
    - **Consequences:** No server is needed, but the interface is unofficial and can break without notice.
    - **Source:** user instruction, 2026-12-18 (Dexcom Share); ASSUMPTION: direct access, without a server
- **DEC-3 - Write a new client instead of adopting an existing project**
    - **Context:** The owner expects existing Dexcom libraries to have parts that do not work well.
    - **Decision:** dexcom-friend gets its own Dexcom Share client. Existing projects serve as references.
    - **Consequences:** More work, but failures and recovery can be designed for this device.
    - **Source:** user instruction, 2026-12-18. The specific weaknesses to avoid are `TBD`.
- **DEC-4 - Build with the Arduino framework, PlatformIO and pioarduino**
    - **Context:** The owner works in CLion. The display library needs a recent Arduino core for the ESP32.
    - **Decision:** PlatformIO builds the firmware, using the community pioarduino platform.
    - **Alternatives:** Arduino IDE, used for the first test; the standard `espressif32` platform, whose core is older;
      ESP-IDF without Arduino.
    - **Consequences:** The build depends on a community project. `platformio.ini` uses pioarduino's moving `stable`
      address, so the platform version can change between builds.
    - **Source:** SpecDD /dexcom-friend.sdd; current configuration in `platformio.ini`
- **DEC-5 - Draw with GFX Library for Arduino**
    - **Decision:** The display is driven by this library, pinned to version 1.7.0.
    - **Consequences:** It supports the CO5300, and the owner confirmed that the hello world built with it works on the
      board. Touch needs a separate library.
    - **Source:** current configuration in `platformio.ini`
- **DEC-6 - Keep settings in the ESP32's internal storage**
    - **Decision:** All settings, including passwords, are kept in the chip's non-volatile storage.
    - **Alternatives:** A microSD card is easier to edit, but anyone who removes it can read unencrypted passwords. A
      split is possible: passwords inside, everything else on the card.
    - **Consequences:** No card is needed. Internal storage is not encrypted by default either, so someone with the device
      and the right tools could read it.
    - **Source:** ASSUMPTION: proposed by Claude in SpecDD /src/settings/settings.sdd

## SpecDD Realization

- `SpecDD /dexcom-friend.sdd`: project-wide rules, build configuration and credential handling.
- `SpecDD /src/src.sdd`: startup order and boundaries between the parts.
- `SpecDD /src/glucose/glucose.sdd`: reading, trend, unit and age.
- `SpecDD /src/dexcom/dexcom.sdd`: Dexcom Share login, fetching, recovery and errors.
- `SpecDD /src/wifi/wifi.sdd`: network connection and reconnection.
- `SpecDD /src/settings/settings.sdd`: stored settings and setup flow.
- `SpecDD /src/display/display.sdd`: glucose screen, status messages and touch.

## Acceptance Criteria

- **AC-1:** With valid credentials and the right region, the device shows the same latest reading as the Dexcom app.
- **AC-2:** Over one hour of normal operation, each new reading appears without user action.
- **AC-3:** After the Wi-Fi is switched off for 2 minutes and back on, readings resume without a restart.
- **AC-4:** With no new data, the value is replaced by "no recent data" once the last reading is over 15 minutes old.
- **AC-5:** Test readings below, inside and above the thresholds appear in three distinct colours.
- **AC-6:** A changed setting is still in effect after a power cycle, without re-flashing.
- **AC-7:** Touching the screen visibly changes the brightness or wakes the display.
- **AC-8:** A deliberately caused hang leads to an automatic restart. The endurance test length is `TBD`.
- **AC-9:** A search of the source, repository and serial output finds no password, and the screen never shows one.

## Risks

- **Dexcom changes or blocks the unofficial interface.** The device then shows an error instead of a value, and the client
  needs an update.
- **Login errors are ambiguous.** Dexcom can report a wrong region or a missing follower as a wrong password, so the
  message must mention all three.
- **Repeated failed logins could lock the wearer's account.** The client must wait between attempts.

## Open Issues

- Which Dexcom system is used: G6, G7 or ONE+? Is the login a username, an email address or a phone number?
- Which Dexcom Share region applies?
- Which weaknesses of existing projects must this one avoid? This completes `DEC-3`.
- How are settings entered? A setup page opened over the device's own Wi-Fi needs a phone or computer, and a serial
  console needs a computer. SpecDD /src/settings/settings.sdd currently requires changes "on the device without a
  computer", which rules out the serial console.
- Should settings stay in internal storage, move to a microSD card or be split? This confirms or replaces `DEC-6`.
- How does the device get the correct time? Internet time (NTP) is the usual choice, but no spec covers it yet.
- Should the pioarduino platform be fixed to one release? `DEC-4` currently allows it to change between builds.
- Which library drives the CST820 touch chip?
