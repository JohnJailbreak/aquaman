# Working on Aquaman

## Status and priorities

The first hardware target is iPhone 13 (iPhone14,5), iOS 17.0 build 21A329, Dopamine 3, rootless. The owner uses Windows and installs Deb files with Sileo or Filza. Keep the macOS workflow as the release build. The current package version lives in `control`.

[**v0.2.0 is released**](https://github.com/JohnJailbreak/aquaman/releases/tag/v0.2.0) at `bfbf89b`. It adds an optional CCSupport module and a live contact overlay to the [v0.1.0 baseline](https://github.com/JohnJailbreak/aquaman/releases/tag/v0.1.0). [Branch run #7](https://github.com/JohnJailbreak/aquaman/actions/runs/52679140643) and [tag run #8](https://github.com/JohnJailbreak/aquaman/actions/runs/52782012710) passed. Both downloaded release Debs passed `SHA256SUMS` and `tools/check_deb.py` and matched the tag run’s artifacts byte for byte. The separate branch build has different timestamps, Mach-O UUIDs and corresponding signature hashes. Use the release checksums for installs.

**Next step is on-device testing.** Install `com.johnjailbreak.aquaman_0.2.0_iphoneos-arm64.deb` on the target above. Wait for the owner's report before changing the hooks or classifier thresholds. Host replays and static ABI checks passed. No on-phone result has been supplied. Never describe water accuracy, crash freedom, gesture interception, haptics, sandbox access or Dopamine injection as device-verified without a report.

Before changing the defaults, obtain a startup check with a rising screen-report count, both labeled profiles and short contact logs with the intended actions marked. Open questions include the built-in sender usage and normalized coordinates on the target, HID radii at lift, which quality fields are populated, timer delivery through the saved dispatcher, gravity updates and access to mobile preference domains. Review false accepts at all screen edges and false rejects during short typing taps first.

Follow [the device checklist](docs/DEVICE_TEST.md) with and without CCSupport. Verify marker placement after rotation, session teardown on lock, snapshot transport between the two real daemons and that windows never intercept touches. Check the optional features independently of the startup gate. Get an actual phone trace before making compatibility or threshold changes.

## Local checks

Run commands at the repository root. The portable suite needs Bash, a C11 compiler with AddressSanitizer and UndefinedBehaviorSanitizer, and Python 3.9 or later. No SDK is needed for the replay suite.

```sh
python3 tools/verify_hid.py
python3 tools/settings_docs.py
tools/test.sh
git diff --check
```

For offline HID field verification use `python3 tools/verify_hid.py --source /path/to/IOHIDFamily` with the pinned Apple headers. Only use `--write` to regenerate the field table after reviewing the sources and digests. Use `python3 tools/settings_docs.py --write` after editing settings. The optional firmware audit is documented in [DESIGN.md](docs/DESIGN.md). It uses local extracted images and class dumps. Do not commit firmware, Apple binaries or dumps.

## Theos packages

Use a recursive Theos checkout, the iPhoneOS 16.5 SDK, ldid, and a compiler supporting the current arm64e ABI. The pinned sources and checksums are in `tools/bootstrap-ci.sh`. Set `THEOS` to the checkout. On macOS use the selected Xcode toolchain. On Linux older compilers can emit an incompatible arm64e slice even if the link succeeds. Keep the binary check enabled.

```sh
umask 022
make clean THEOS_PACKAGE_SCHEME=rootless
make package FINALPACKAGE=1 THEOS_PACKAGE_SCHEME=rootless
python3 tools/check_deb.py rootless packages/*_iphoneos-arm64.deb
make clean THEOS_PACKAGE_SCHEME=
make package FINALPACKAGE=1 THEOS_PACKAGE_SCHEME=
python3 tools/check_deb.py rootful packages/*_iphoneos-arm.deb
```

Rootless is the default. An explicitly empty scheme selects rootful. If older versions also exist, pass the exact current filenames to the checker. Both packages must contain arm64 and modern arm64e slices, target iOS 16.0, have valid signing data, correct Substrate paths, root/wheel ownership and exactly the declared dependencies. The package step normalizes numeric ownership using `tools/normalize_owner.py`. The checker verifies the SHA-256 code pages and the isolation of all four components. Update both bundle versions with `control` before release.

## CI and releases

The workflow runs on pushes, pull requests and manual dispatch. Check every pushed revision and wait for each run. The macOS 26 Intel pool avoids capacity failures observed on hosted Arm runners. Xcode still builds both arm64 and arm64e for iOS. The job runs portable checks, installs pinned inputs into its temporary directory, builds and inspects both schemes and uploads separate artifacts. On macOS, `tools/test.sh` also runs `Tests/Darwin/LiveChannel.m` with real libnotify and separate reader and publisher processes. The test substitutes a contact snapshot and preferences. Device sandbox and lock checks still require the phone. If a run ends before checkout, inspect check-run annotations for runner allocation errors.

```sh
gh run list --commit "$(git rev-parse HEAD)"
gh run watch RUN_ID --exit-status
gh run view RUN_ID --log-failed
gh run download RUN_ID --dir build/artifacts
```

Correct failures in source and rerun. When a release is authorized, match the tag to the Debian version, wait for a green branch run, then push the version tag on that verified commit. The release job requires both Debs and SHA256SUMS. Verify the tag run, download the release into a fresh directory, verify the digest list and re-run both package checks. Never move a published tag or commit build products. Keep workflow actions pinned by commit and the SDK and signing tool pinned by digest.

## File map and invariants

- `Aquaman.x` contains the single Logos hook. `Runtime/AQTargets.def` lists the measured method encodings. `Runtime/AQRuntime.m` handles preflight, command scheduling, the saved original implementation, volume keys and dispatch. No per-app UIKit hooks. No kernel or controller changes.
- `HID/AQFields.h` is generated from Apple sources. `HID/AQHID.c` decodes, validates and rewrites hand collections. `Runtime/AQIO.m` resolves IOKit, checks a private test hand and replenishes single-use event shells off the input path. Never infer constants from examples or hook a guessed selector.
- `Core/AQEngine.c` owns the contact lifecycle. Every delivered contact must have exactly one begin followed by one end or cancellation. Maintain index and identity. A withheld quick tap needs a begin before its end. Do not leak hidden child masks to the parent. Cancel visible paths before swallowing for calibration. Test expiry, index reuse, mixed frames, mode changes and reserve exhaustion.
- `Core/AQClassifier.c` measures finger and water evidence. `Core/Settings.def` is the sole definition of preference keys, defaults, ranges and labels. `Core/AQSettings.c` validates combinations, the OS gate and volume sequences. `Core/AQCalibration.c` reduces labeled summaries to percentiles and candidate thresholds.
- Keep the event callback bounded. No allocations, formatting, direct logging, disk access or synchronous communication with another process per event. Debug summaries go through the bounded worker queue in `Runtime/AQDiagnostics.m`. Never persist raw positions or key contents. Keep startup and fault logs concise.
- Unknown OS revisions, missing classes, ABI changes and malformed input fail open. Off mode must preserve original events, arguments and return values. Absorb physical remnants of already withheld paths through lift. Build all synthetic transitions before editing native input. Leave cancellation capacity at every possible remaining hand size.
- `Shared/AQStore.m` owns validated preferences, status, profiles, log writing and Darwin notification names from its header. `Preferences/AQControllers.m` drives the PreferenceLoader pane. `Feedback/AQFeedback.m` runs in SpringBoard for banners, haptics, orientation and log relay. Keep presentation outside the daemon.
- `ControlCenter/AQShowerModule.m` is a separate CCSupport-discovered bundle. Keep ControlCenterUIKit out of every other target. Do not add a Debian dependency. The Settings icon PNGs are exports of `ControlCenter/SettingsIcon.svg` at 29, 58 and 87 pixels.
- `Runtime/AQPublisher.m` serves the optional SpringBoard viewer on its own queue. `Core/AQDisplay.c` samples existing slots, `Shared/AQChannel.c` transports volatile state and `Feedback/AQOverlay.m` draws it. No write or branch in the touch callback for the overlay. Never export session IDs or coordinates. Suppress markers when lock state is unknown.
- `Tests/` exercises portable C logic with deterministic replays, randomized stream accounting, fake HID collections, calibration bounds, supply starvation, marker verdicts, torn frames and simulated notification failures. The fake notify header is confined to the channel test. Add a failing replay before fixing a lifecycle or scoring regression.
- `README.md` is the device guide. `docs/DESIGN.md` records the architecture and limitations. `docs/HOOKS.csv` and `docs/UI.csv` contain inspection evidence only. Use `python3 tools/verify_hooks.py --ui /path/to/21A329` on separately extracted ControlCenterUIKit and SpringBoard images with class dumps. Keep these in sync with behavior.
