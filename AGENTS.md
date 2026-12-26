# Application context

<!-- CODECRAFT_APPLICATION_START -->
Generated from project.yaml. Run `codecraft lock-project .` after reviewing changes.

## Project

Name: SnapShake

Purpose: Shake a reTerminal Sticky to fetch the latest photo from a RICOH GR over BLE and Wi-Fi, develop it bottom-up on the e-paper display and keep it like an instant print.

Device: reterminal-sticky; Target: esp-idf/reterminal-sticky; example: epd&#95;hello.

## Target users

- RICOH GR IV owners who shoot black-and-white street photos

## Scenarios

- Shake right after taking a photo to print the latest JPEG on the Sticky
- Shake a sleeping Sticky to wake it, reconnect to the camera and fetch the latest photo
- Leave the developed photo on a magnetic surface with the display unpowered

## Bill of materials

- {"item":"Seeed Studio reTerminal Sticky","quantity":1,"source":"https://www.seeedstudio.com/reTerminal-Sticky-p-6861.html"}
- {"item":"RICOH GR IV camera","quantity":1,"source":null}

Missing hardware facts and physical compatibility remain unknown.
<!-- CODECRAFT_APPLICATION_END -->

Read docs/development/application-workflow.md and the selected Device entry. Builds never flash. Device writes require explicit authorization and an identified device. Preserve sourced hardware facts and custom rules.

## SnapShake rules

- Product scope, architecture, milestones and acceptance criteria: `docs/需求计划.md`. Interaction and develop algorithm: `方案.md`, `prototype.html`. Reply to the user in Chinese.
- Toolchain: `source tools/idf-env.sh`, then `codecraft lock-project .` after reviewing changes and `codecraft build-project .`. Write build logs outside the workspace; stray files break the source lock.
- Keep GPIO8 (microSD CS) driven high while the panel uses SPI2; floating, it makes the panel miss commands. Device results go in `docs/真机测试记录.md`.
- Host tests: `tests/snapshake_core/run.sh`, `tests/snap_motion/run.sh`, `tests/camera_link/run.sh` and `tests/bsp_epd/run.sh`. Keep `snapshake_core` free of ESP-IDF headers.
- Branches: `main` holds released versions, `develop` is the integration branch. Work on `feat/*`, `fix/*`, `chore/*` or `docs/*` cut from `develop` and merge back with `--no-ff` after the build and host tests pass. Conventional Commits. Never push without the user's request.
- Flashing overwrites the firmware on the Sticky. Ask the user first and confirm the board and port. Never burn eFuses, enable flash encryption or secure boot.
- `~/Documents/SnapBadge-JS`, `~/Documents/BabyWeek` and `~/.gemini/antigravity/scratch/sticky-dino-game` are read-only references. Record the source commit when code is imported.
- `components/camera`, `ricoh` and `geo` are unchanged imports from SnapBadge-JS `cde9421`; put SnapShake code in `camera_link`.
- Camera hotspot credentials stay in RAM: never log them, never write them to flash. Turn the camera hotspot off on every exit path.
- Use the panel's built-in OTP waveforms only; never write a custom LUT (`0x32`).
- Say "verified" only for behaviour observed on the real device. A successful build is not device verification.
