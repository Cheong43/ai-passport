<p align="right">
  <a href="README.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Lin Passport · FoloToy AI Passport

Lin Passport is a personal application for the [FoloToy AI Passport](https://github.com/FoloToy/ai-passport)
(ESP32-C3, 240×320 display, three buttons). It replaces the hardware-test demo
of the upstream `main` branch with three redesigned pages:

| Page | Description |
| --- | --- |
| **Badge** | Identity card with a monogram, name, GitHub handle, badge ID and a QR code for the GitHub profile. |
| **Habits** | One habit with a local check-in heatmap (53 weeks, today outlined), a 12-week detail view and streak/goal statistics; check-ins are kept in NVS across power cycles. |
| **AI Recorder** | Streams microphone audio (16 kHz PCM16) to a local AI gateway over WebSocket, plays the reply and shows the session state. |

Wi-Fi, the recorder gateway and the habit name/goal are entered on a setup
page served by the badge itself (`http://192.168.4.1`) on first boot. With
Wi-Fi the badge sets its date from network time; offline it keeps the date on
its internal clock and flags a guessed date after a power loss.

- [Application guide and on-device checklist](/docs/applications/lin-passport.md)
- [Environment setup](/docs/development/engineering/environment-setup.md)
- [Build and test](/docs/development/engineering/build-and-test.md)
- [Hardware guide](/docs/hardware-design/AI_HARDWARE_DEVELOPMENT_GUIDE.md)

```bash
source <esp-idf-v5.5.3>/export.sh
./tools/validate.sh                 # repository checks, host tests, verified merged image
```

The board support package under `components/bsp` is unchanged from upstream;
application code and tests live in `main/` and `tests/`.
