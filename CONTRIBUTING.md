# Contributing

Thanks for helping improve the ESP32-CAM Object & Distance Detector!

## Setup

1. Install [PlatformIO](https://platformio.org/install) (VS Code extension or CLI).
2. `cp include/secrets.example.h include/secrets.h` and add your Wi-Fi credentials.
3. `pio run -e esp32cam` should build without warnings.

## Before opening a pull request

- [ ] `pio test -e native`: all unit tests pass (add tests for new logic in `lib/vision`)
- [ ] `pio run -e esp32cam`: builds without new warnings
- [ ] `pio check -e esp32cam`: no new cppcheck defects
- [ ] `clang-format -i` applied to changed C/C++ files (config in `.clang-format`)
- [ ] Public functions and classes have Doxygen comments (`doxygen Doxyfile` adds no new warnings)
- [ ] `CHANGELOG.md` updated under **[Unreleased]**
- [ ] Tested on real hardware where behaviour changed (mention the board in the PR)

## Code guidelines

- **Keep `lib/vision` hardware-independent.** No Arduino or ESP-IDF headers, so it
  stays testable on the host.
- No dynamic allocation in the per-frame hot path. Allocate in `begin()`.
- Data shared between FreeRTOS tasks goes through `VisionPipeline` and its mutex.
  Hand out copies, never pointers into shared buffers.
- Names: `PascalCase` types, `camelCase` functions and variables, `kPascalCase`
  constants, trailing underscore for members (`width_`).

## Commits and branches

- Branch from `master`: `feature/<topic>`, `fix/<topic>`, `docs/<topic>`.
- Use [Conventional Commits](https://www.conventionalcommits.org/):
  `feat(vision): add blob tracking`, `fix(http): handle empty body`.
- Keep commits focused. One logical change per commit.

## Releases

1. Bump `APP_VERSION` (`include/app_config.h`) and `PROJECT_NUMBER` (`Doxyfile`).
2. Move the **[Unreleased]** notes in `CHANGELOG.md` under a new version heading.
3. `git tag -a vX.Y.Z -m "vX.Y.Z" && git push --follow-tags`.
   CI builds the firmware and attaches it to the GitHub release.
