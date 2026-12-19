# Similar projects and Dexcom Share background

Background research only. The requirements live in the `.sdd` specs (see `/dexcom-friend.sdd`).

## Similar projects and what they were made for
These are for comparison: what each was built for, and where it falls short of what we want. None of them has been checked in depth yet. That's the next step.

| Project | Language / platform | Data source | Main intent | Notes / likely gaps |
|---|---|---|---|---|
| [pydexcom](https://pypi.org/project/pydexcom/) | Python (PC / server) | Dexcom Share | Simple, reliable Python client for Share; the reference implementation most others copy | Not for microcontrollers. Documents the pitfalls: needs at least one follower, wrong region looks like "invalid password", older versions didn't support G7 phone/email logins |
| [cgm.js](https://github.com/brettfarrow/cgm.js) / [dexcom-share-api](https://github.com/aud/dexcom-share-api) | JavaScript | Dexcom Share | pydexcom ports for JS | Same API knowledge, different language |
| [rsdexcom](https://awesome.ecosyste.ms/projects/github.com%2Fsedyn%2Frsdexcom) | Rust on ESP32 | Dexcom Share | Share client that runs directly on an ESP32 | Rust, not Arduino. Closest in spirit (no server in between) |
| [ESP32_Dex](https://github.com/Hynesman/ESP32_Dex) (+ Dexcom_follow library) | Arduino / PlatformIO, FreeRTOS | Dexcom Share ("Follow") | Small OLED glucose display on an original ESP32 | Tested only on original ESP32 and a tiny SSD1306 OLED. Closest Arduino reference for the Share logic |
| [m5dex](https://github.com/andrewchilds/m5dex) | M5StickC Plus | Dexcom | Miniature wearable/desk CGM display | Tied to M5 hardware |
| [glucose-display](https://trendshift.io/repositories/151784) | ESP32-S3 touchscreen | Dexcom (path not yet checked) | Bedside display | Similar hardware class, worth reading for UI ideas |
| [CyberDisplay](https://github.com/d3xr/CyberDisplay) | M5 ATOM Matrix | Nightscout | LED-matrix glance display with trend arrows and colours | Needs a Nightscout server, not Share directly |
| [esphome-dexcom](https://github.com/Fabian-Schmidt/esphome-dexcom) | ESPHome | Bluetooth, read directly from the sensor | Read the sensor over Bluetooth, no cloud | Different approach: no internet needed, but more fragile and depends on the sensor model |

Known Share-wide problems (from pydexcom's notes and the Home Assistant forums):
- **Unofficial API:** it has changed before. In 2021 a change to the outside-US servers broke clients.
- **Vague errors:** a wrong region, wrong account type or missing follower all come back as "invalid password".
- **Regions:** there are separate servers for the US, outside the US, and Japan.
- **Unsupported sensors:** Stelo isn't supported by Share.
- **No real-time alternative:** the official Dexcom API is delayed by up to an hour.

