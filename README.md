# cgm-friend

A research project: firmware for a small desk or bedside screen that shows Dexcom glucose readings.

<p align="center">
  <img src="docs/images/glucose-in-range.png" width="300" alt="Glucose screen: 118 mg/dL in green with a steady trend arrow, the time, the age of the reading and a 3-hour graph">
</p>

> [!WARNING]
> **This is not a medical device. Do not use it for medical treatment.**
>
> - cgm-friend is a personal research project. It has not been tested, certified or approved for any medical purpose.
> - Do not use it to diagnose, to monitor a patient, to dose insulin, or to make any other treatment decision. Always use
>   your official Dexcom app or receiver, or a blood glucose meter, and follow the advice of your doctor.
> - Do not rely on it to warn you. Readings can be wrong, late or missing, and its reminders can fail without notice.
>   They do not replace the alarms of your official Dexcom app or receiver.
> - **The creator guarantees nothing**, neither about the device and its software nor about anything that happens
>   because of them. See [No warranty and no liability](#no-warranty-and-no-liability).

## What it does

The firmware runs on the Waveshare ESP32-S3-Touch-AMOLED-1.8, **version 2**. It fetches readings from Dexcom Share over
Wi-Fi and shows:

- the latest glucose value in mg/dL or mmol/L, coloured by range, with its trend and age
- a graph of the last 1, 3 or 6 hours
- a "no recent data" message instead of the value when the newest reading is more than 15 minutes old
- optional reminders after a long time above or below the chosen range

Dexcom Share is reached through an unofficial interface, which can change or stop working at any time.

## Screens

The pictures are drawn by the firmware's own display code, with made-up readings.

<table>
  <tr>
    <td align="center"><img src="docs/images/glucose-in-range.png" width="180" alt="118 mg/dL in green with a 3-hour graph"><br>In range</td>
    <td align="center"><img src="docs/images/glucose-high.png" width="180" alt="194 mg/dL in yellow, rising, with a 6-hour graph"><br>High, last 6 hours</td>
    <td align="center"><img src="docs/images/glucose-reminder.png" width="180" alt="62 mg/dL in orange, low for 50 min, with buttons to snooze or ignore"><br>Low reminder</td>
    <td align="center"><img src="docs/images/glucose-stale.png" width="180" alt="No recent data, last reading 24 min ago"><br>No recent data</td>
  </tr>
</table>

Touch the screen with two fingers to open the menu:

<table>
  <tr>
    <td align="center"><img src="docs/images/menu-settings-1.png" width="180" alt="Settings menu: Thresholds, Reminders, Display, Night and idle, Phone setup"><br>Settings</td>
    <td align="center"><img src="docs/images/menu-settings-2.png" width="180" alt="Settings menu, second page: Time, Wi-Fi, Reset"><br>Settings, after More</td>
    <td align="center"><img src="docs/images/menu-thresholds.png" width="180" alt="Thresholds: very high 250, high 180, low 70, very low 54, unit mg/dL"><br>Thresholds</td>
    <td align="center"><img src="docs/images/menu-editor.png" width="180" alt="Editor for the high threshold with minus and plus buttons"><br>Changing a value</td>
  </tr>
  <tr>
    <td align="center"><img src="docs/images/menu-reminders.png" width="180" alt="Reminders: on, high after 120 min, low after 30 min, volume normal"><br>Reminders</td>
    <td align="center"><img src="docs/images/menu-display.png" width="180" alt="Display: brightness, rotation and skin"><br>Display</td>
    <td align="center"><img src="docs/images/menu-night.png" width="180" alt="Night and idle: night from 22:00 until 07:00, off after 6 h"><br>Night &amp; idle</td>
    <td align="center"><img src="docs/images/menu-wifi.png" width="180" alt="Wi-Fi: add a network, or open a known one"><br>Wi-Fi</td>
  </tr>
</table>

## Try it

You need the board, a microSD card, [PlatformIO](https://platformio.org) and a Dexcom account with Share turned on.

1. Create a file named `cgm-friend.cfg` in the root of the microSD card:

   ```ini
   wifi_ssid=HomeNet
   wifi_password=secret
   dexcom_username=jane_doe
   dexcom_password=secret
   # us, ous (outside the US) or jp
   dexcom_region=ous
   # mgdl or mmol
   unit=mmol
   ```

   The passwords are stored on the card as plain text, so keep the card safe.

2. Put the card in the board, connect the board over USB, then build and upload the firmware:

   ```sh
   pio run -t upload
   ```

Touch the screen with two fingers to open the menu, where most settings can be changed. All settings are described in
[src/settings/settings.sdd](src/settings/settings.sdd).

To run the unit tests on your computer, use `pio test -e native`.

## No warranty and no liability

The project is provided "as is", without warranty of any kind. The creator does not guarantee that the device or its
software works, is accurate, is available, is safe or is fit for any purpose.

You build and use it entirely at your own risk. To the extent permitted by law, the creator is not liable for any
consequence of using it or of being unable to use it, including injury or other harm to health, wrong or missed
readings, missed reminders, loss of data and damage to property.

Sections 15 and 16 of the [license](LICENSE) contain the full disclaimer of warranty and limitation of liability.

## License

Copyright (C) 2026 spake

This program is free software: you can redistribute it and/or modify it under the terms of the GNU General Public
License as published by the Free Software Foundation, version 3 of the License.

This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY; without even the implied
warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the [GNU General Public License](LICENSE) for more
details.

Third-party libraries and the SpecDD files in `.agents` and `.specdd` remain under their own licenses.

cgm-friend is not affiliated with, endorsed by or supported by Dexcom or Waveshare. Dexcom is a trademark of
Dexcom, Inc.
