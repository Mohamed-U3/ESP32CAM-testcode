# Architecture {#architecture}

[TOC]

## Data flow

```
 OV2640 ──JPEG 640x480──► esp_camera_fb_get()
                              │
                              ├──► copy into shared JPEG buffer ──► /stream (port 81), /capture
                              │
                              ▼
                 esp_jpg_decode(scale 1/8) + luma
                              │  80x60 grayscale
                              ▼
                   vision::MotionDetector
          background model ─► |diff| > T ─► 3x3 dilation
          ─► 8-connected labelling (union-find) ─► boxes
                              │  boxes (grid coords) x8 ─► frame coords
                              ▼
                  vision::DistanceEstimator
          pinhole D = W·f / w ─► EMA ─► zone (hysteresis) ─► trend
                              │
                              ▼
                       PipelineSnapshot ──► /api/status (JSON) ──► web UI overlay
                                         └─► status LED (main loop)
```

## Tasks and concurrency

| Task                | Core | Role                                                     |
|---------------------|------|----------------------------------------------------------|
| `vision`            | 1    | Capture, decode, detect, estimate distance (VisionPipeline) |
| `httpd` (port 80)   | any  | UI, REST API (HttpServer)                                |
| `httpd` (port 81)   | any  | MJPEG stream (HttpServer::handleStream)                  |
| Arduino `loopTask`  | 1    | Status LED and serial log                                |
| Wi-Fi / LwIP        | 0    | Network stack                                            |

All state shared between the vision task and the HTTP tasks lives in
VisionPipeline, protected by a single FreeRTOS mutex. Consumers receive
**copies** (PipelineSnapshot, a JPEG byte vector), so the lock is held only
for a `memcpy`.

## Why the JPEG is decoded at 1/8 scale

The OV2640 produces compressed JPEG in hardware. Decoding the full 640x480
frame in software would take most of the frame budget. The JPEG decoder can
instead output a 1/8-scale image almost for free: it uses only the DC
coefficient of each 8x8 block. That yields the 80x60 grid the detector needs,
while the stream keeps full resolution.

## Detection algorithm

1. **Background model.** Each pixel keeps a running average in Q8.8 fixed point.
   Background pixels adapt with `alpha = 2^-backgroundLearnShift`; foreground
   pixels adapt far more slowly (`2^-foregroundLearnShift`), so an object that
   stops moving is absorbed only after several seconds.
2. **Foreground mask.** `|frame - background| > diffThreshold`.
3. **Global-change guard.** If more than `globalChangeRatio` of the frame
   changes at once (light switched on, camera bumped), the background is rebuilt.
4. **Dilation (3x3)** joins fragments of the same object. The resulting boxes
   are shrunk back by one pixel so distance estimates are unbiased.
5. **Connected components.** Two-pass labelling with 8-connectivity and a
   union-find table with path halving: O(N) for N pixels.
6. Blobs smaller than `minBlobPixels` are dropped; the rest are sorted by size.

## Distance estimation

See vision::DistanceEstimator. The largest blob is taken as the primary target.
Its pixel width goes through the pinhole model, an exponential moving average,
and a hysteresis zone classifier. Its rate of change gives the
approaching/receding trend.

### Accuracy notes

* The pinhole model assumes the object's **real width is known**. For the
  motion detector that is the configured *object width*; in AI mode each COCO
  class has a typical width.
* Error grows with distance: at 80x60, one grid cell spans 8 frame pixels,
  so a 30 cm object at 3 m (about 50 px wide) is resolved to roughly ±15 %.
* Calibrate once per lens. Clone ESP32-CAM boards ship with different lenses.
