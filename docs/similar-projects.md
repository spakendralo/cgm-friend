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


## Dexcom Share API, as used by pydexcom

Checked on 2026-12-25 against pydexcom `main` at commit `3447aa0` (2026-08-11), files `pydexcom/const.py`,
`dexcom.py`, `glucose_reading.py` and `errors.py`. The API is unofficial and can change.

**Servers** (base URL + endpoint):

| Region | Base URL | Application ID |
|---|---|---|
| US | `https://share2.dexcom.com/ShareWebServices/Services/` | `d89443d2-327c-4a6f-89e5-496bbb0317db` |
| OUS | `https://shareous1.dexcom.com/ShareWebServices/Services/` | `d89443d2-327c-4a6f-89e5-496bbb0317db` (same as US) |
| JP | `https://share.dexcom.jp/ShareWebServices/Services/` | `d8665ade-9673-4e27-9ff6-92db4ce13d13` |

**Calls.** All three are `POST` with header `Accept-Encoding: application/json`:
1. `General/AuthenticatePublisherAccount`. JSON body `{"accountName", "password", "applicationId"}`. Returns the account
   ID as a JSON string (a UUID).
2. `General/LoginPublisherAccountById`. JSON body `{"accountId", "password", "applicationId"}`. Returns the session ID
   as a JSON string.
3. `Publisher/ReadPublisherLatestGlucoseValues?sessionId=…&minutes=…&maxCount=…`. Empty JSON body `{}`. `minutes` is
   at most `1440` and `maxCount` at most `288`. The latest reading is `minutes=1440&maxCount=1`. Returns a JSON array,
   which is empty when there are no readings in that window.

The account ID can be kept, so a new session only needs call 2. An ID of `00000000-0000-0000-0000-000000000000` means
failure. Never send it: a glucose read with that session returns an empty non-JSON body.

**Reading fields.** `Value` is an integer in mg/dL. `Trend` is a string: `None`, `DoubleUp`, `SingleUp`, `FortyFiveUp`,
`Flat`, `FortyFiveDown`, `SingleDown`, `DoubleDown`, `NotComputable`, `RateOutOfRange`. `DT` looks like
`Date(1691455258000-0400)`: epoch milliseconds, then the UTC offset where the reading was taken. The milliseconds are
already UTC, and the offset is only for showing local time. `WT` and `ST` exist, but pydexcom doesn't use them.

**Errors.** Error responses use a non-2xx HTTP status with a JSON body `{"Code", "Message"}`:
- `SessionIdNotFound` and `SessionNotValid`: the session expired. Log in again and retry the read once.
- `AccountPasswordInvalid`: wrong password. Dexcom also reports a wrong region or a missing follower this way.
- `SSO_AuthenticateMaxAttemptsExceeded`: too many failed logins, the account is temporarily locked.
- `SSO_InternalError` with `Cannot Authenticate by AccountName` or `…by AccountId` in the message: a login failure.
- `InvalidArgument` naming `accountName`, `password` or `UUID`: a bad request field.

**TLS.** As of 2026-12-25, all three servers use Google Trust Services certificates: leaf, then `WE1`, then `GTS Root R4`.

pydexcom converts to mmol/L with `0.0555`. This project uses `/ 18.0` (see `/src/glucose/glucose.sdd`). The two give
the same result to one decimal place except near rounding boundaries.
