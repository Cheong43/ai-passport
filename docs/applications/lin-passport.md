<p align="right">
  <a href="lin-passport.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Lin Passport (personal application)

Lin Passport is the owner's personal application for the FoloToy AI Passport
(ESP32-C3, 240×320 panel, three physical buttons). It replaces the hardware-test
demo with its own screens and keeps the BSP drivers unchanged. The application
lives on the `feature/personal-passport` branch. Everything on the badge is
local: there is no GitHub access and no cloud service.

| Page | What it shows | Controls |
| --- | --- | --- |
| **Badge** | Cream identity card: monogram, name, GitHub handle, title, badge ID and a QR code linking to the GitHub profile. | OK click: enlarged QR. OK long: card → big QR → details. |
| **Habits** | One habit with a check-in heatmap (53 weeks in two half-year blocks, today outlined), a 12-week detail view with statistics and a date view. | OK click: check in today / undo (date view: confirm the date). OK long: switch view (date view: open or close the setup network). UP/DOWN in the date view: −1 / +1 day. |
| **AI Recorder** | Session orb coloured by state (offline / connecting / listening / thinking / speaking / error), network and gateway status, session timer and a microphone level meter. Streams 16 kHz PCM to the local AI gateway and plays the reply. | OK click: start, pause or resume the microphone. OK long: end the session. |

UP and DOWN move between the three pages (wrapping). Each page remembers its
own view. The status bar shows the battery percentage when the gauge is
available and hides it when not.

## Habit check-ins and the date

The habit record is a 53-week window of days, one bit per day, stored in NVS.
Each week is a Sunday-to-Saturday column; the last column is the current week,
so the days after today in it are drawn dimmed. Checking in toggles today's
bit; the statistics show the current run (today, or yesterday when today is
still open), the longest run, this week's count against the weekly goal, this
month's count and the total. The window advances one whole week at a time as
the date passes each Saturday; nothing is written to flash unless a day
changes or a check-in is toggled.

The board has no battery-backed RTC, so the date comes from a small clock
record kept in NVS (`main/pp_clock.c`):

- **While powered** the ESP32-C3 RTC keeps running, including through software
  resets (reflashing, the reset button) and future deep sleep. The day changes
  24 hours after the last anchor in this mode.
- **With Wi-Fi** the badge asks a public NTP server (`pool.ntp.org`,
  `ntp.aliyun.com`) for the time once after connecting. From then on the date
  follows real local time (fixed UTC+8), including midnight, until power is
  lost.
- **After a power loss** the RTC restarts, so the real date is unknown. The
  badge assumes a new day began after the last day it showed and marks the
  date **assumed** on the habits page. Open the date view (OK long twice) and
  press UP/DOWN to move the date by a day, then OK to confirm it. Every
  additional power cycle before confirmation moves the assumed date forward by
  one more day, so confirm the date after each power-up when offline.
- **First boot** uses the firmware build date as the assumed date.

## First-run setup

1. Build and flash the firmware (see below). On the first boot the badge
   raises an open Wi-Fi network named `LinPassport-XXXX` and shows a setup
   overlay.
2. On a phone or laptop, join that network and open `http://192.168.4.1`.
3. Enter the 2.4 GHz Wi-Fi name and password, the recorder gateway URL printed
   by the local gateway (for example
   `ws://192.168.1.20:8788/passport?token=<device token>`), and optionally the
   habit name (up to 23 characters) and the weekly goal (1–7 days).
4. Submit. The badge joins the Wi-Fi network with the entered credentials while
   the setup network is still up; only a successful join is stored in NVS. If
   it fails, the previous settings stay and the form is shown again.

When the stored Wi-Fi cannot be reached after several attempts the badge
returns to the setup network. To change the habit name, goal, Wi-Fi or gateway
later, open the habits page's date view and hold OK to raise the setup network
again (the badge stays connected to Wi-Fi meanwhile); hold OK again to close it.

## Data and persistence

All records live in the NVS namespace `pp_app` as versioned, CRC-checked blobs
(`pp_blob`):

| Key | Content | Default |
| --- | --- | --- |
| `profile` | name, GitHub handle, title, badge ID, QR text | Zhichang Lin / `Cheong43` / `GH-13105267` / `https://github.com/Cheong43` |
| `habit` | habit name, weekly goal, 371 check-in bits and the window start | "Daily check-in", 7 per week, nothing checked |
| `clock` | date anchor, last seen day, real-time flag | build date, assumed |
| `netcfg` | Wi-Fi credentials, gateway URL, habit name, weekly goal | empty (starts the setup network) |

A merged-image flash from `0x0` may reset NVS; use segmented flashing at the
component offsets to keep records (see the
[firmware layout policy](../development/engineering/firmware-layout.md#flashing-and-stored-data)).

## Architecture

```text
main/main.c            application task: navigation, date clock, habit actions, session effects, all LVGL updates
main/pp_nav.[ch]       screen/view navigation rules (pure C, host-tested)
main/pp_session.[ch]   recorder session state machine and effects (pure C)
main/pp_habit.[ch]     check-in record, window roll, statistics, calendar math, heatmap layout (pure C)
main/pp_clock.[ch]     date keeping: anchor, power-loss guess, network time (pure C)
main/pp_pcm.[ch]       playback ring buffer and RMS level (pure C)
main/pp_blob.[ch]      CRC-sealed record layout for NVS (pure C)
main/pp_profile.[ch]   badge profile and defaults (pure C)
main/pp_netcfg.[ch]    setup-form parsing and URL rules (pure C)
main/pp_store.[ch]     NVS load/save of the four records
main/pp_net.[ch]       Wi-Fi station, setup SoftAP and the HTTP setup form
main/pp_gateway.[ch]   WebSocket client: event parsing, PCM uplink/downlink
main/pp_audio.[ch]     microphone and playback workers over bsp_audio
main/pp_qr.[ch]        QR code to a 1-bit indexed LVGL image
main/pp_ui.[ch]        LVGL pages: badge, habits, recorder, setup overlay
main/third_party/qrcodegen  Nayuki QR encoder (MIT, unmodified v1.8.0)
components/bsp         unchanged board support package
```

Button, Wi-Fi and WebSocket callbacks only enqueue messages for the
application task; LVGL is touched under `bsp_lvgl_lock()` only. Audio workers
and the WebSocket client run in their own tasks. Bluetooth is disabled in
`sdkconfig.defaults` to leave internal RAM for Wi-Fi, LVGL and audio.

Set `PP_SELFTEST=1` in the environment to build a self-test image that checks
today in on its first boot and verifies on the next boot that the record came
back from NVS, then undoes the check-in (see `habit_selftest()` in `main.c`).

## Build, test, flash

```bash
source <esp-idf-v5.5.3>/export.sh
./tools/validate.sh --static     # repository checks + host tests (test_pp_*.c)
./tools/validate.sh --firmware   # verified merged image at build/FoloToy-AI-Passport-full.bin
./tools/validate.sh              # complete gate
```

The host tests replay gateway event sequences, roll the check-in window,
verify streak/statistics and layout coordinates, walk the date clock through
midnight, resets, power loss and network time, exercise the ring buffer, seal
and corrupt NVS records, and validate setup-form input. Flash the verified
merged image at `0x0` for a blank device or an intentional refresh.

## On-device acceptance checklist

- [ ] Badge: card renders with the name, handle, ID and a scannable QR; OK
      click swaps between card and big QR; OK long shows the details view.
- [ ] Habits: the heatmap renders as two half-year blocks with month labels
      and today outlined; OK click marks today and the streak/total update;
      OK click again removes it; OK long cycles to the 12-week detail and date
      views; a power cycle keeps the record (the date is marked assumed).
- [ ] Setup: the `LinPassport-XXXX` network appears, `http://192.168.4.1`
      loads the form, a wrong password is rejected and a correct one is saved.
- [ ] Recorder: with the gateway running, OK click connects, the orb turns
      teal (listening), speech is transcribed and answered, the reply plays,
      and OK long ends the session ("Offline").
- [ ] Status bar battery matches the gauge; no reboot loops or watchdog logs.

## Known limits (first slice)

- The UI text is English; the built-in Montserrat fonts carry no CJK glyphs.
- The badge profile is edited by rebuilding with different defaults; the habit
  name and goal are edited on the setup page.
- The date after a power loss without Wi-Fi is a guess (see above).
- No hardware AEC: speaker output may be picked up by the microphone during
  replies; OK click mutes the microphone while the reply plays.
- Deep sleep and light sleep are not part of this slice.
