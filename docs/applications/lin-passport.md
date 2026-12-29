<p align="right">
  <a href="lin-passport.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Lin Passport (personal application)

Lin Passport is the owner's personal application for the FoloToy AI Passport
(ESP32-C3, 240×320 panel, three physical buttons). It replaces the hardware-test
demo with its own screens and keeps the BSP drivers unchanged. The application
lives on the `feature/personal-passport` branch.

| Page | What it shows | Controls |
| --- | --- | --- |
| **Badge** | Cream identity card: monogram, name, GitHub handle, title, badge ID and a QR code linking to the GitHub profile. | OK click: enlarged QR. OK long: card → big QR → details. |
| **GitHub Habits** | Contribution heatmap for the last 53 weeks drawn as two half-year blocks, the last 12 weeks at reading size, and a statistics view (total, active days, longest/current run, busiest day). | OK click: sync from the LAN proxy. OK long: year → detail → statistics. |
| **AI Recorder** | Session orb coloured by state (offline / connecting / listening / thinking / speaking / error), network and gateway status, session timer and a microphone level meter. Streams 16 kHz PCM to the local AI gateway and plays the reply. | OK click: start, pause or resume the microphone. OK long: end the session. |

UP and DOWN move between the three pages (wrapping). Each page remembers its
own view. The status bar shows the battery percentage when the gauge is
available and hides it when not.

## First-run setup

1. Build and flash the firmware (see below). On the first boot the badge
   raises an open Wi-Fi network named `LinPassport-XXXX` and shows a setup
   overlay.
2. On a phone or laptop, join that network and open `http://192.168.4.1`.
3. Enter:
   - the 2.4 GHz Wi-Fi name and password;
   - the recorder gateway URL printed by the local gateway, for example
     `ws://192.168.1.20:8788/passport?token=<device token>`;
   - the heatmap proxy URL, for example
     `http://192.168.1.20:8790/heatmap.json`.
4. Submit. The badge joins the Wi-Fi network with the entered credentials while
   the setup network is still up; only a successful join is stored in NVS. If
   it fails, the previous settings stay and the form is shown again.

When the stored Wi-Fi cannot be reached after several attempts the badge
returns to the setup network so it can be reconfigured without reflashing.

## Host side

### Heatmap proxy

The badge has no PSRAM and keeps its RAM for LVGL, audio and the recorder
WebSocket, so it does not negotiate TLS with GitHub. A small standard-library
Python proxy reads the contribution calendar through the already authenticated
`gh` CLI and serves it as compact JSON over plain HTTP on the LAN:

```bash
gh auth login          # once, as the GitHub account whose heatmap is shown
python3 tools/github_heatmap_proxy.py --user Cheong43 --port 8790
```

The proxy prints the URL to enter on the badge. It caches the calendar for five
minutes and holds no token itself. The badge caches the last record in NVS, so
the heatmap survives power cycles and shows the last sync even offline.

### Recorder gateway

The recorder speaks the `/passport` WebSocket protocol of the owner's local
gateway (`passport-protocol.js` in the `moss-i-test` project): the gateway
negotiates 16 kHz PCM16 mono with the upstream model and pushes
`media.configured`; only then does the badge stream 640-byte (20 ms) frames
while the microphone is on, toggle it with `mic_state`, and end a session with
`session.close` before closing the socket. Downlink binary PCM is played through
a 400 ms ring buffer; `response.interrupted` and `response.audio.stop` flush it.

## Data and persistence

All records live in the NVS namespace `pp_app` as versioned, CRC-checked blobs
(`pp_blob`):

| Key | Content | Default |
| --- | --- | --- |
| `profile` | name, GitHub handle, title, badge ID, QR text | Zhichang Lin / `Cheong43` / `GH-13105267` / `https://github.com/Cheong43` |
| `heatmap` | up to 53 weeks of daily counts, start date, fetch time | empty until the first sync |
| `netcfg` | Wi-Fi credentials, gateway URL, proxy URL | empty (starts the setup network) |

A merged-image flash from `0x0` may reset NVS; use segmented `idf.py flash` to
keep settings (see the [firmware layout policy](../development/engineering/firmware-layout.md#flashing-and-stored-data)).

## Architecture

```text
main/main.c            application task: navigation, session effects, all LVGL updates
main/pp_nav.[ch]       screen/view navigation rules (pure C, host-tested)
main/pp_session.[ch]   recorder session state machine and effects (pure C)
main/pp_heatmap.[ch]   heatmap record parser, calendar math, statistics, cell layout (pure C)
main/pp_pcm.[ch]       playback ring buffer and RMS level (pure C)
main/pp_blob.[ch]      CRC-sealed record layout for NVS (pure C)
main/pp_profile.[ch]   badge profile and defaults (pure C)
main/pp_netcfg.[ch]    setup-form parsing and URL rules (pure C)
main/pp_store.[ch]     NVS load/save of the three records
main/pp_net.[ch]       Wi-Fi station, setup SoftAP and the HTTP setup form
main/pp_heatmap_sync.[ch]  HTTP fetch of the proxy record, cache to NVS
main/pp_gateway.[ch]   WebSocket client: event parsing, PCM uplink/downlink
main/pp_audio.[ch]     microphone and playback workers over bsp_audio
main/pp_qr.[ch]        QR code to a 1-bit indexed LVGL image
main/pp_ui.[ch]        LVGL pages: badge, habits, recorder, setup overlay
main/third_party/qrcodegen  Nayuki QR encoder (MIT, unmodified v1.8.0)
components/bsp         unchanged board support package
```

Button, Wi-Fi, WebSocket and sync callbacks only enqueue messages for the
application task; LVGL is touched under `bsp_lvgl_lock()` only. Audio workers
and the WebSocket client run in their own tasks. Bluetooth is disabled in
`sdkconfig.defaults` to leave internal RAM for Wi-Fi, LVGL and audio.

## Build, test, flash

```bash
source <esp-idf-v5.5.3>/export.sh
./tools/validate.sh --static     # repository checks + host tests (test_pp_*.c)
./tools/validate.sh --firmware   # verified merged image at build/FoloToy-AI-Passport-full.bin
./tools/validate.sh              # complete gate
```

The host tests replay gateway event sequences, parse real proxy records,
verify streak statistics and layout coordinates, exercise the ring buffer,
seal and corrupt NVS records, and validate setup-form input. Flash the
verified merged image at `0x0` for a blank device or an intentional refresh.

## On-device acceptance checklist

- [ ] Badge: card renders with the name, handle, ID and a scannable QR; OK
      click swaps between card and big QR; OK long shows the details view.
- [ ] Habits: cached or synced heatmap renders as two half-year blocks with
      month labels; OK long cycles to the 12-week detail and statistics views;
      OK click syncs and reports "Updated"; power-cycle keeps the heatmap.
- [ ] Setup: the `LinPassport-XXXX` network appears, `http://192.168.4.1`
      loads the form, a wrong password is rejected and a correct one is saved.
- [ ] Recorder: with the gateway running, OK click connects, the orb turns
      teal (listening), speech is transcribed and answered, the reply plays,
      and OK long ends the session ("Offline").
- [ ] Status bar battery matches the gauge; no reboot loops or watchdog logs.

## Known limits (first slice)

- The UI text is English; the built-in Montserrat fonts carry no CJK glyphs.
- The badge profile is edited by rebuilding with different defaults; no
  on-device editor yet.
- No hardware AEC: speaker output may be picked up by the microphone during
  replies; OK click mutes the microphone while the reply plays.
- The heatmap proxy must run on the LAN; direct HTTPS to GitHub is not
  attempted on the device.
- Deep sleep and light sleep are not part of this slice.
