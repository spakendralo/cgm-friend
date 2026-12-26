# Domain Definition: Glucose Viewing

## Purpose

A person wearing a continuous glucose monitor (CGM) has a new glucose value every few minutes. Glucose Viewing covers
showing that value to the wearer, or to people around them, at a glance and without opening a phone app.

The central risk is a display that looks right but is wrong: an old or missing value that appears current.

## Basis of This Draft

The owner stated the purpose: show the live glucose level from Dexcom Share on the ESP32 device. The rest was proposed by
Claude in the first requirements draft. The owner reviewed every proposed item on 2026-12-25; confirmed items cite that
confirmation in their source.

## Scope

In scope:

- Obtaining the latest reading from the CGM vendor's service.
- Presenting its value, direction and age.
- Making missing, old or failed data recognizable.
- Pointing out that the value has stayed out of range for a long time (ISSUE-13; owner decision, 2026-12-26).

Out of scope (confirmed by the owner, 2026-12-25):

- Treatment advice, insulin dosing and diagnosis.
- Replacing the alarms of the CGM vendor's own app or receiver.
- Measuring glucose or communicating with the sensor itself.

## Actors

- **Wearer:** the person wearing the sensor. Their account publishes the readings.
- **Viewer:** anyone reading the display. This may be the wearer.
- **Owner:** the person who sets up and maintains the device.

The wearer is also the owner. Viewers are the wearer and other people near the device, such as family members (owner,
2026-12-25). The display can therefore be seen by people other than the wearer.

## Terminology

- **CGM:** continuous glucose monitor, a worn sensor that reports glucose regularly.
- **Reading:** one glucose value with its trend and the time it was measured.
- **Trend:** the direction and speed of change, normally shown as an arrow.
- **Age:** the time since the reading was measured, not since it was downloaded.
- **Stale reading:** a reading too old to be presented as the current value.
- **Range:** the band a value falls in, such as low, in range or high, divided by thresholds.
- **Reminder:** a statement on the display, which may come with a short sound, that the value has been above or below range for a given time.
- **mg/dL and mmol/L:** the two glucose units. 18 mg/dL is about 1 mmol/L.
- **Dexcom Share:** Dexcom's cloud service that passes the wearer's readings to followers.
- **Publisher account:** the wearer's Dexcom account, as opposed to a follower's account.

## Business Objectives

- **BO-1:** A viewer can see the wearer's current glucose level on a dedicated device.
    - **Source:** user instruction, 2026-12-18
- **BO-2:** A viewer is never misled about whether the displayed value is current.
    - **Source:** owner confirmation, 2026-12-25

## Domain Requirements

- **BR-1 - MUST:** The latest available reading is shown with its trend and age.
    - **Source:** BO-1; owner confirmation, 2026-12-25 (trend and age are needed to interpret the value)
    - **Verified by:** `AC-1`
- **BR-2 - MUST:** A stale reading is never presented as the current value.
    - **Source:** BO-2
    - **Verified by:** `AC-2`
- **BR-3 - MUST:** When no current reading is available, the viewer can see that and the reason, when known.
    - **Source:** BO-2
    - **Verified by:** `AC-3`
- **BR-4 - MUST:** Values can be shown in mg/dL or mmol/L, as chosen by the viewer. The number format identifies the
  unit: mmol/L values always have exactly one decimal place with a decimal comma (for example `6,8`), and mg/dL values
  are always positive whole numbers (for example `123`). No unit label is shown.
    - **Source:** owner instruction, 2026-12-25
    - **Verified by:** `AC-4`
- **BR-5 - MUST:** When current readings have stayed above or below range for longer than a set time, and the value is
  not already heading back, the viewer is reminded of it. A reminder states only which side of the range and for how
  long (`CON-1`).
    - **Source:** ISSUE-13 (an alert on crossing a threshold does not catch a value that stays there); owner decision,
      2026-12-26
    - **Verified by:** `AC-7`

## Safety and Privacy

- **CON-1 - MUST:** The display is presented as a convenience, not as a medical device, an alarm or a basis for
  treatment decisions.
    - **Source:** owner confirmation, 2026-12-25 (readings arrive through an unofficial interface with no availability guarantee)
    - **Verified by:** `AC-5`
- **CON-2 - MUST:** Glucose data and account credentials are sent only to the service that supplies the readings.
    - **Source:** owner confirmation, 2026-12-25 (glucose data is sensitive health information)
    - **Verified by:** `AC-6`

## Solutions

- `glucose-viewing/dexcom-friend`: a desk or bedside display that shows readings from Dexcom Share.

## External Systems

- **Dexcom Share:** supplies the readings. The interface used by community projects is unofficial and can change without
  notice.
- **Dexcom's official developer API:** delayed by up to an hour, so it does not satisfy `BO-1`.

Background and links: `docs/similar-projects.md`.

## Acceptance Criteria

- **AC-1:** With a current reading available, a viewer can state the value, its direction and its age from the display.
- **AC-2:** When readings stop arriving, the last value stops being presented as current once it is stale.
- **AC-3:** With the network disconnected or login rejected, the display says there is no current data and why.
- **AC-4:** The same reading can be shown in either unit. mmol/L values always show one decimal place after a comma,
  mg/dL values never show a decimal, and no unit label appears.
- **AC-5:** The notice required by `CON-1` is visible to the owner during first-time setup.
- **AC-6:** A review of the solution's outgoing connections finds no other recipient of glucose data or credentials.
- **AC-7:** After the value has stayed out of range for the set time without heading back, a viewer can tell from the
  display on which side and for how long. The wording contains no advice.

## Open Issues

None as of 2026-12-25.
