# Changelog

All notable changes to this project are documented in this file.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/),
and the project uses [Semantic Versioning](https://semver.org/).

## [Unreleased]

## [1.0.0] - 2026-12-12

### Added
- On-device object detection: background subtraction, 3x3 dilation and
  8-connected component labelling on an 80x60 grid decoded at 1/8 scale from the
  camera JPEG.
- Monocular distance estimation (pinhole model) with EMA smoothing,
  Near/Medium/Far zones with hysteresis, and an approaching/receding trend.
- One-step focal-length calibration (`POST /api/calibrate`).
- Web UI with live MJPEG stream, box overlay, target card, settings and calibration.
- Optional browser-side AI mode (TensorFlow.js COCO-SSD) with per-class distance.
- REST API (`/api/status`, `/api/info`, `/api/settings`, ...).
- Settings persisted in NVS; Wi-Fi station mode with access-point fallback and mDNS.
- Red status LED alert while an object is near.
- Unity unit tests, cppcheck, clang-format, Doxygen and GitHub Actions CI/CD.
