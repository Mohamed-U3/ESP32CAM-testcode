# ESP32-CAM Object & Distance Detector

[![PlatformIO](https://img.shields.io/badge/PlatformIO-espressif32%406.7.0-orange?logo=platformio)](https://platformio.org)
[![Framework](https://img.shields.io/badge/framework-Arduino%20(ESP--IDF%204.4)-blue)](https://github.com/espressif/arduino-esp32)
[![C++17](https://img.shields.io/badge/C%2B%2B-17-informational)](https://en.cppreference.com/w/cpp/17)
[![License: MIT](https://img.shields.io/badge/license-MIT-green)](LICENSE)

Firmware for the **AI-Thinker ESP32-CAM** that **detects objects** with the
on-board OV2640 camera and estimates **how far away they are**
(**near / medium / far**, distance in metres, approaching or receding), all on the
ESP32 itself. Results appear live in a browser over Wi-Fi.

An optional **AI mode** runs a COCO-SSD neural network in the browser. It adds
**labels for 80 object classes** (person, chair, bottle, phone, …), each with its own
distance estimate.

---

## Table of contents

- [Features](#features)
- [How it works](#how-it-works)
- [Hardware](#hardware)
- [Quick start](#quick-start)
- [Wi-Fi setup (captive portal)](#wi-fi-setup-captive-portal)
- [Using the web UI](#using-the-web-ui)
- [Calibration](#calibration)
- [REST API](#rest-api)
- [Project structure](#project-structure)
- [Development](#development)
- [Troubleshooting](#troubleshooting)
- [Limitations and roadmap](#limitations-and-roadmap)
- [License](#license)

---

## Features

| | |
|---|---|
| **On-device detection** | Background subtraction, 3x3 dilation and 8-connected component labelling (union-find) on an 80x60 grid, capped at 20 fps |
| **Distance estimation** | Pinhole camera model `D = W·f / w`, EMA smoothing, one-step calibration |
| **Near / Medium / Far** | Zone classification with **hysteresis** (no flicker at boundaries) |
| **Motion trend** | Radial velocity in m/s and an *approaching* / *receding* / *steady* trend |
| **AI labels (optional)** | COCO-SSD (TensorFlow.js) in the browser, per-class real-world widths |
| **Web UI** | Live MJPEG stream with box overlay, target card, settings, calibration |
| **REST API** | JSON status, settings and calibration endpoints |
| **Persistence** | Settings kept in NVS flash across reboots |
| **Wi-Fi manager** | Captive portal: join the camera's access point and the setup page opens automatically. Scan, pick a network, save |
| **Robust networking** | Station mode with automatic access-point fallback, mDNS `esp32cam.local` |
| **Status LED** | Red LED lights while an object is *near*; heartbeat otherwise |
| **Engineering** | Unit tests (Unity), cppcheck, clang-format, Doxygen, GitHub Actions CI/CD |

## How it works

```mermaid
flowchart LR
    CAM[OV2640<br/>JPEG 640x480] --> FB[Frame buffer]
    FB -->|copy| JPEG[(Latest JPEG)]
    JPEG --> STREAM[/stream :81/]
    JPEG --> CAP[/capture/]
    FB -->|decode 1/8 + luma| GRAY[80x60 grayscale]
    GRAY --> MD[MotionDetector<br/>background subtraction<br/>+ connected components]
    MD -->|boxes| DE[DistanceEstimator<br/>pinhole + EMA<br/>+ hysteresis]
    DE --> SNAP[(PipelineSnapshot)]
    SNAP --> API[/api/status/]
    SNAP --> LED[Status LED]
    API --> UI[Web UI overlay]
    CAP --> AI[COCO-SSD in browser] --> UI
```

1. The camera produces **hardware JPEG** frames at 640x480.
2. Each frame is decoded at **1/8 scale** to an 80x60 grayscale grid. This is cheap
   because the decoder uses only the DC coefficient of each 8x8 block.
3. **vision::MotionDetector** compares the grid with an adaptive background model.
   Pixels that changed are grouped into objects (bounding boxes).
4. **vision::DistanceEstimator** converts the width of the largest object into a
   distance with the **pinhole model**, then smooths it and sorts it into a zone.
5. The web UI draws the boxes over the live stream and shows the distance.

> **Why can one camera measure distance?** A single image has no depth.
> If you know how wide an object really is (`W`), its apparent width in pixels
> (`w`) shrinks in proportion to distance: `D = W · f / w`, where `f` is the lens
> focal length in pixels. `f` is measured once by [calibration](#calibration).

The design is described in detail in [docs/architecture.md](docs/architecture.md).

## Hardware

| Part | Notes |
|---|---|
| AI-Thinker ESP32-CAM | OV2640 camera, 4 MB PSRAM |
| USB-to-serial adapter | FTDI / CP2102 / CH340, **5 V** supply, 3.3 V logic, *or* an ESP32-CAM-MB USB board |
| 5 V supply, at least 1 A | Weak USB ports cause brownout resets |

### Wiring for flashing (USB-serial adapter)

| Adapter | ESP32-CAM |
|---|---|
| 5V | 5V |
| GND | GND |
| TX | U0R (GPIO3) |
| RX | U0T (GPIO1) |
| — | **GPIO0 → GND** while flashing (remove the jumper and press RESET to run) |

With an **ESP32-CAM-MB** board, just plug in USB. The board handles boot mode itself.

## Quick start

**Requirements:** [VS Code](https://code.visualstudio.com/) with the
[PlatformIO IDE](https://platformio.org/install/ide?install=vscode) extension,
or the [PlatformIO Core CLI](https://docs.platformio.org/en/latest/core/installation/index.html).

```bash
# 1. Get the code
git clone <your-repo-url> esp32cam-object-distance
cd esp32cam-object-distance

# 2. (Optional) compile in Wi-Fi credentials. You can skip this and use
#    the Wi-Fi setup page instead (see below). This file is git-ignored.
cp include/secrets.example.h include/secrets.h
#    -> edit WIFI_SSID / WIFI_PASSWORD

# 3. Build, flash and open the serial monitor
pio run -e esp32cam -t upload
pio device monitor
```

The serial log prints the address (example output):

```
=== ESP32-CAM Object & Distance Detector v1.0.0 (a1b2c3d) ===
[sys] PSRAM: yes, free heap 281432 bytes
[cam] ready, 640x480 JPEG
[wifi] using credentials saved from the setup page
[wifi] connecting to "HomeWiFi"........
[wifi] connected to "HomeWiFi", IP 192.168.1.42, RSSI -54 dBm
[wifi] mDNS: http://esp32cam.local
[http] UI:     http://192.168.1.42/
[http] stream: http://192.168.1.42:81/stream
[vision] 12.4 fps | 1 obj | 0.84 m (medium, approaching)
```

Open **http://esp32cam.local** (or the IP) in a browser.

## Wi-Fi setup (captive portal)

If the camera has no Wi-Fi credentials, or cannot join the configured network
within 15 s, it starts its own access point and a **captive portal**:

1. On your phone or laptop, join the Wi-Fi network **`ESP32-CAM-Detect`**
   (password **`esp32cam`**).
2. The **Wi-Fi setup page opens automatically**, just like hotel Wi-Fi.
   If it doesn't, open **http://192.168.4.1/wifi** (any `http://` address works too).
3. Pick your network from the scan list (or type a hidden SSID), enter the password,
   and press **Save & connect**.
4. The camera restarts and joins your network. Reconnect your device to that
   network and open **http://esp32cam.local**. If the connection fails, the access
   point comes back after about 20 s so you can try again.

You can change the network at any time from the **Wi-Fi** link in the main UI
(`/wifi`). **Forget saved network** erases the saved credentials.

**Credential priority:** credentials saved from the setup page (kept in NVS flash) →
`include/secrets.h` → captive portal.

> **How it works:** in access-point mode the camera runs a DNS server that answers
> *every* domain with its own IP (192.168.4.1). When a phone or laptop joins, the OS
> runs its connectivity check (`/generate_204` on Android,
> `/hotspot-detect.html` on Apple devices, `/connecttest.txt` on Windows). That
> request reaches the camera and is redirected to `/wifi`, so the OS shows the page
> as a sign-in screen.

## Using the web UI

| Element | Description |
|---|---|
| **On-device detection** | Boxes from the ESP32 detector. The largest object is the *target*, coloured by zone: 🔴 near · 🟠 medium · 🟢 far |
| **AI labels (browser)** | Loads TensorFlow.js + COCO-SSD from a CDN (the **viewing device needs internet**) and labels objects in `/capture` frames |
| **Closest target** | Distance, zone, trend (↓ approaching / ↑ receding / → steady), velocity |
| **Settings** | Saved to flash on **Save** |

### Settings

| Setting | Key | Default | Meaning |
|---|---|---|---|
| Object width | `objW` | 0.30 m | Real width of what you want to range (e.g. 0.45 for a person's shoulders) |
| Focal length | `focal` | 500 px | Lens focal length at 640 px width. Set it by calibrating |
| Near below | `near` | 0.60 m | Threshold for **near** |
| Far above | `far` | 1.50 m | Threshold for **far** |
| Hysteresis | `hyst` | 0.08 m | Margin that must be crossed to change zone |
| Smoothing α | `alpha` | 0.35 | EMA weight of new samples (1 = no smoothing) |
| Sensitivity threshold | `diff` | 25 | Grey-level change that counts as motion (lower = more sensitive) |
| Min blob size | `minPix` | 6 | Smallest object, in 80x60 grid pixels |
| Background adapt | `bgShift` | 4 | Background learning rate 2^-n (higher = slower) |
| Red LED when near | `alertLed` | on | Light the red LED while the target is near |

## Calibration

Distance accuracy depends on the focal length. ESP32-CAM clones ship with
different lenses, so calibrate once:

1. Set **Object width** to the real width of a reference object (for example
   an A4 sheet held landscape = **0.297 m**) and press **Save**.
2. Hold the object **face-on** at a measured distance, e.g. **1.00 m**.
   Move it slightly so the detector picks it up. Check that its box fits the object.
3. Enter the distance and press **Calibrate**. The new focal length is saved.

In **AI mode**, calibration uses the class width of the largest recognised object
(e.g. stand 2 m away so the *person* class is detected).

## REST API

All endpoints return JSON. `POST` bodies are `application/x-www-form-urlencoded`.

| Method | Path | Description |
|---|---|---|
| GET | `/` | Web UI |
| GET | `/capture` | Latest JPEG frame (header `X-Frame-Id`) |
| GET | `:81/stream` | MJPEG stream |
| GET | `/api/status` | Detections and distance reading |
| GET | `/api/info` | Version, git revision, heap, RSSI, resolution |
| GET | `/api/settings` | Current settings |
| POST | `/api/settings` | Update any subset of settings |
| POST | `/api/settings/reset` | Restore factory settings |
| POST | `/api/calibrate` | `distance=<m>`: calibrate on the current largest object |
| POST | `/api/background/reset` | Rebuild the background model |
| GET | `/wifi` | Wi-Fi setup page |
| GET | `/api/wifi/status` | Mode (`ap`/`sta`), connected and configured SSID, IP |
| GET | `/api/wifi/scan` | Scan results, or `{"scanning":true}` while a scan runs |
| POST | `/api/wifi/scan` | Start a fresh scan |
| POST | `/api/wifi` | `ssid=<name>&password=<pw>`: save credentials and restart |
| POST | `/api/wifi/forget` | Erase saved credentials and restart |

```bash
curl http://esp32cam.local/api/status
curl -X POST -d "objW=0.45&near=0.8&far=2.0" http://esp32cam.local/api/settings
curl -X POST -d "distance=1.0" http://esp32cam.local/api/calibrate
```

Example `/api/status` response (values are illustrative):

```json
{
  "frame": 1832, "timestamp": 152340, "fps": 12.41, "processingUs": 21850,
  "frameWidth": 640, "frameHeight": 480, "gridWidth": 80, "gridHeight": 60,
  "foreground": 0.0712,
  "objects": [ { "x": 248, "y": 120, "w": 152, "h": 216, "pixels": 21504 } ],
  "primary": { "valid": true, "distance": 0.987, "raw": 1.012, "velocity": -0.214,
               "proximity": "medium", "trend": "approaching" }
}
```

## Project structure

```
├── platformio.ini            Build environments (esp32cam, native) and cppcheck config
├── include/
│   ├── app_config.h          Pins, network, camera and pipeline constants
│   └── secrets.example.h     Wi-Fi credential template (copy to secrets.h)
├── lib/vision/               Hardware-independent library (unit-tested on the host)
│   └── src/
│       ├── vision_types.h        BoundingBox
│       ├── motion_detector.*     Background subtraction + connected components
│       └── distance_estimator.*  Pinhole distance, EMA, hysteresis, trend
├── src/
│   ├── main.cpp              Boot sequence, status LED, serial log
│   ├── camera_driver.*       OV2640 initialisation (AI-Thinker pin map)
│   ├── vision_pipeline.*     FreeRTOS task: capture -> decode -> detect -> estimate
│   ├── http_server.*         Web UI, REST API, MJPEG stream (esp_http_server)
│   ├── http_util.*           JSON builder, form parsing, redirects
│   ├── wifi_portal.*         Wi-Fi setup page, its API, captive-portal redirects
│   ├── settings_store.*      Runtime settings persisted in NVS
│   └── wifi_manager.*        Credentials (NVS), station mode, AP + captive DNS, mDNS
├── web/
│   ├── index.html            Main UI (gzipped into the firmware at build time)
│   └── wifi.html             Wi-Fi setup / captive-portal page
├── scripts/
│   ├── embed_web.py          Pre-build: web/*.html -> include/generated/*.h
│   └── build_info.py         Pre-build: stamps the git revision into the firmware
├── test/                     Unity unit tests for lib/vision
├── docs/architecture.md      Design notes (also part of the Doxygen site)
├── Doxyfile                  API documentation config
└── .github/workflows/ci.yml  Format, test, build, static analysis, docs, release
```

## Development

| Task | Command |
|---|---|
| Build firmware | `pio run -e esp32cam` |
| Flash | `pio run -e esp32cam -t upload` |
| Serial monitor (with exception decoder) | `pio device monitor` |
| Unit tests on the host (needs GCC/MinGW) | `pio test -e native` |
| Static analysis (cppcheck) | `pio check -e esp32cam` |
| Format code | `clang-format -i src/*.cpp src/*.h include/*.h lib/vision/src/* test/*/*.cpp` |
| API documentation | `doxygen Doxyfile`, then open `docs/api/html/index.html` |

### Workflow

* **Branches:** `master` is always releasable. Work on `feature/<name>` or
  `fix/<name>` branches and merge through pull requests.
* **Commits:** [Conventional Commits](https://www.conventionalcommits.org/)
  (`feat:`, `fix:`, `docs:`, `refactor:`, `test:`, `chore:`).
* **Versioning:** [Semantic Versioning](https://semver.org/). Bump `APP_VERSION`
  in `include/app_config.h` and `PROJECT_NUMBER` in `Doxyfile`, update
  [CHANGELOG.md](CHANGELOG.md), then tag `vX.Y.Z`. CI attaches the firmware binaries
  to a GitHub release.
* **CI** (GitHub Actions) runs on every push and pull request: clang-format check,
  native unit tests, firmware build, cppcheck, Doxygen. On `master`, the docs are
  published to GitHub Pages.

See [CONTRIBUTING.md](CONTRIBUTING.md) for details.

## Troubleshooting

| Symptom | Fix |
|---|---|
| `Brownout detector was triggered` reboot loop | Use a solid 5 V / 1 A or better supply and a short USB cable. Do not power from 3.3 V |
| `Camera init failed: 0x105` / `0x20001` | Ribbon cable not seated (lift the latch, reinsert, close). Wrong board? This firmware targets AI-Thinker |
| `PSRAM: NO` | Board without PSRAM: the firmware falls back to 320x240 automatically |
| Upload fails / `Failed to connect` | Bridge GPIO0 to GND and press RESET before uploading. Swap TX/RX |
| `esp32cam.local` does not resolve | Use the IP from the serial log. Android and older Windows versions lack mDNS |
| Boxes flicker or show noise | Raise *Sensitivity threshold* or *Min blob size*. Avoid flickering light |
| Object disappears when it stops | By design: still objects merge into the background after several seconds. Use AI mode for static scenes |
| Setup page doesn't pop up after joining the AP | Open **http://192.168.4.1/wifi** manually. Some phones need *Stay connected* / *Use network as is*, or need mobile data or Private DNS turned off |
| Wrong Wi-Fi password saved | Wait about 20 s for the `ESP32-CAM-Detect` access point to return and enter it again |
| AI mode won't load | The **viewing device** needs internet (CDN). Not available in AP mode |
| Distances consistently off | [Calibrate](#calibration) and set *Object width* to the real object |

## Limitations and roadmap

* The on-device detector finds **objects that move or appear**. It has no notion of
  *what* they are; for class labels use **AI mode**.
* Monocular distance needs the **real object width**. Expect about ±10–20 % error
  after calibration, rising with distance.
* One MJPEG client at a time on port 81. Other clients can use `/capture`.

Planned:

- [ ] On-device CNN (ESP-DL / TFLite Micro, e.g. person or FOMO models)
- [ ] OTA firmware updates
- [ ] Multi-object tracking with IDs
- [ ] MQTT / webhook alerts on *near* events

## License

[MIT](LICENSE)
