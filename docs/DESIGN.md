# Aquaman design

The [original plan](https://github.com/JohnJailbreak/aquaman/blob/cb626e6b963e148b1ecc51aa1581a227e0c82b2b/docs/DESIGN.md) predates the first source file. This revision includes the verified implementation and inspection results. The first target is an iPhone 13 (iPhone14,5) on iOS 17.0, build 21A329. The tweak runs in an existing jailbreak. It changes no firmware, driver, entitlement or sandbox policy.

## One decision before routing

The only touch hook goes in **backboardd**, at `-[BKHIDSystem processEvent:sender:dispatcher:]` in BackBoardHIDEventFoundation. On the normal hardware path, `_BKIOHIDEventCallback` leads to `_BKHandleIOHIDEventFromSender`. That code resolves the sender and dispatcher, then passes the address of an event reference to the shared HID system. The method forwards to the registered processor and returns 1. A withheld frame can therefore return 1 without entering the processor chain. All downstream destinations see the same decision, including SpringBoard's gesture paths. Already addressed synthetic redirects, Pencil, indirect pointers and external touchpads are outside the hardware-screen scope.

I examined the iPhone14,5 restore images with `ipsw` 3.1.764. The extracted framework and daemon class dumps agree on the long-long result and inout double pointer. The selector's encoding in the framework is `q40@0:8N^^{__IOHIDEvent}16@24@32`. In each sampled framework, the method returns 1 after a call. The addresses here are **unslid inspection evidence only**. The implementation must never use an address or ivar offset.

| iOS | Apple build | BackBoardHIDEventFoundation UUID | BKHIDSystem method | Direct touch processor method |
|---|---|---|---|---|
| 16.0 | 20A362 | 831D4021-A7C7-3F10-B1FA-856DE2B81F85 | 0x1bfbc402c | 0x10003f034 |
| 17.0 | 21A329 | 60768CEB-0B9E-37E3-B5CB-27C4FC5D8C3F | 0x1ca7ed070 | 0x100044040 |
| 18.0 | 22A3354 | 685AF00B-C06D-3347-A93A-0AD9DD95C672 | 0x1ce8911bc | 0x10000b078 |
| 26.0 | 23A341 | 86FEC26B-C02A-3378-B69A-786080B64686 | 0x2224349b4 | 0x10004b5a8 |
| 27.0 | 24A437 | E40614A8-22FD-371B-B81F-6CD4A20550AB | 0x22abcd848 | 0x22ac90e40 |

For 16, 17, 18 and 26 the direct processor is in `/usr/libexec/backboardd`. On 27 the executable imports it from BackBoardHIDTouchEventProcessor. The common upstream class remains in BackBoardHIDEventFoundation. Each dump has `BKHIDPrimaryEventProcessor` and `BKHIDDirectTouchEventProcessor` with the same three-argument selector, plus `-[BKHIDDirectTouchEventProcessor _handleDirectTouchEvent:service:]`. Neither processor gets another hook. The daemon also contains `BKButtonHIDEventProcessor`. Volume key observations can share the single upstream hook without interposing on the button processor.

The evidence covers the listed builds. Point releases in those OS families are a compatibility assumption subject to a version allowlist, runtime method checks and a HID round-trip check. Future families and unrecognized revisions must fail open. There is no claim of testing a jailbreak on all these systems. Independent runtime headers for comparison are available for [16](https://github.com/qingralf/iOS16-Runtime-Headers/blob/419e481cabff3393288aaa436f2d98e27bc2ed57/PrivateFrameworks/BackBoardHIDEventFoundation.framework/BKHIDSystem.h), [17.0.3](https://github.com/MTACS/iOS-17-Runtime-Headers/blob/d1d960dfaa4107765dd7fcf891e4967c0930d5fd/PrivateFrameworks/BackBoardHIDEventFoundation.framework/BKHIDSystem.h), [18](https://github.com/qingralf/iOS18-Runtime-Headers/blob/cfdd406d3a0bbac8473571dda5482e155b1cc402/PrivateFrameworks/BackBoardHIDEventFoundation.framework/BKHIDSystem.h) and [26](https://github.com/qingralf/iOS26-Runtime-Headers/blob/cbf1d4c4122f3c6807eba36693581882640e5c6c/PrivateFrameworks/BackBoardHIDEventFoundation.framework/BKHIDSystem.h).

### Runtime gate and measured encodings

The [inspection inventory](HOOKS.csv) covers direct-touch methods in 114 restore builds. In 75 of them I also extracted the upstream framework and checked its return sequence. These include every allowed major/minor pair. Empty framework columns mean only the direct processor was checked for that build. Each row names the sample device. Addresses and UUIDs are for offline review and never linked into the tweak.

| OS family | Allowed minor versions | Direct processor samples | Upstream framework samples |
|---|---|---:|---:|
| 16 | 0–7 | 33 | 8 |
| 17 | 0–7 | 22 | 8 |
| 18 | 0–7 | 33 | 33 |
| 26 | 0–6 | 17 | 17 |
| 27 | 0–3 | 9 | 9 |

`AQVersionSupported` assumes compatibility for patch revisions inside these ranges. A new minor or family requires fresh evidence. The version test and runtime checks must both pass. The following 21A329 entries were matched by the class dump's implementation addresses to the type fields in the Mach-O Objective-C method lists. The two different opaque-structure spellings really are present. [AQTargets.def](../Runtime/AQTargets.def) drives both preflight and the offline audit.

| Class and instance selector | 21A329 encoding | Purpose |
|---|---|---|
| `BKHIDSystem processEvent:sender:dispatcher:` | `q40@0:8N^^{__IOHIDEvent}16@24@32` | Only hook. Inout event reference and signed 64-bit result |
| `BKHIDPrimaryEventProcessor processEvent:sender:dispatcher:` | `q40@0:8N^^{__IOHIDEvent}16@24@32` | Verify downstream chain |
| `BKHIDDirectTouchEventProcessor processEvent:sender:dispatcher:` | `q40@0:8N^^{__IOHIDEvent}16@24@32` | Verify direct screen processing |
| `BKHIDDirectTouchEventProcessor _handleDirectTouchEvent:service:` | `v32@0:8^{__IOHIDEvent=}16@24` | Verify direct handler. Single event pointer |
| `BKHIDSystem _asyncScheduleWithHIDEventQuue:` | `v24@0:8@?16` | Schedule on the HID execution path. The spelling matches the dump |
| `BKIOHIDService isBuiltIn` | `B16@0:8` | Ignore external hardware |
| `BKIOHIDService primaryUsagePage`, `primaryUsage` | `I16@0:8` | Require a touchscreen or digitizer usage |
| `BKIOHIDService senderID` | `Q16@0:8` | Preserve the source identity when a report omits it |

The runtime resolves 16 IOKit entry points and exercises two private test fingers, their attributes, sender ID, timestamp and removal. No test hand is submitted. After Logos initialization, the hook must have changed the implementation returned by the runtime. A failed check leaves the original call path in use. A counter increments only for a recognized, valid screen collection. The Settings pane requests a fresh snapshot via Darwin notification. A rising count demonstrates traffic through the hook, independent of a successful signature check.

### Reproduce the inspection

Obtain the Apple restore URL for a build, for example from [the 21A329 metadata](https://api.ipsw.me/v4/ipsw/iPhone14,5/21A329). Use an empty working directory for each build. The two extraction commands read the Apple distribution directly. Some versions require several GB of temporary storage.

```sh
ipsw extract --remote --ranged --files --pattern '^/usr/libexec/backboardd$' --output . "$URL"
ipsw dyld extract "$URL" BackBoardHIDEventFoundation --arch arm64e --objc --output .
cp ./*/usr/libexec/backboardd ./backboardd
ipsw --no-color class-dump -V --re --class '^(BKHIDSystem|BKHIDPrimaryEventProcessor|BKIOHIDService)$' BackBoardHIDEventFoundation > classes.h
ipsw --no-color class-dump -V --re --class '^(BKHIDDirectTouchEventProcessor|BKButtonHIDEventProcessor)$' backboardd > daemon.h
ipsw macho info -l BackBoardHIDEventFoundation
llvm-objdump -d --mattr=+v8.3a BackBoardHIDEventFoundation
```

For 27 also extract `BackBoardHIDTouchEventProcessor` and class-dump `BKHIDDirectTouchEventProcessor` to `touch.h`. Select the actual cache architecture for the device, including `arm64` on A11 or `arm64e_x1` on the sampled iPhone19,4. Keep each directory named for the build. From the source root, run `python3 tools/verify_hooks.py /path/to/21A329` with ipsw on PATH. It checks each signature by implementation address and disassembles the upstream method at that build's address to verify the call and return value. The first six inventory columns come from this command. A directory with only the daemon and its dump gives a direct-processor check on pre-27 builds. Verify behavior on device before treating a build as field-tested. No firmware images, dumps or Apple executables belong in this repository.

### HID contract

Use the last public typed definitions from Apple's [IOHIDFamily-1892.40.8, IOHIDEventTypes.h](https://github.com/apple-oss-distributions/IOHIDFamily/blob/1ca71a23b43de09cb3968515586840eacf817445/IOHIDFamily/IOHIDEventTypes.h). It includes [IOHIDEventFieldDefs.h](https://github.com/apple-oss-distributions/IOHIDFamily/blob/1ca71a23b43de09cb3968515586840eacf817445/IOHIDFamily/IOHIDEventFieldDefs.h) for field IDs. Event type, transducer type, orientation, phase and change masks come from the first file. Field base is type shifted left 16. LP64 IOHIDFloat is double. [IOHIDUsageTables.h](https://github.com/apple-oss-distributions/IOHIDFamily/blob/1ca71a23b43de09cb3968515586840eacf817445/IOHIDFamily/IOHIDUsageTables.h) supplies page and volume usages. [HIDEvent.m](https://github.com/apple-oss-distributions/IOHIDFamily/blob/777ccd9698845aadf711e32d843c8c9b777431d9/HID/HIDEvent.m) shows Apple's C accessors including the options argument to append and remove. Resolve the C functions dynamically and exercise a private test collection before hooking. Never dispatch the self-test.

The LP64 constructor declarations are also checked against [WebKit's IOKit SPI declarations](https://github.com/WebKit/WebKit/blob/main/Source/WebCore/PAL/pal/spi/ios/IOKitSPIIOS.h). This matters for the trailing `boolean_t` parameters. `tools/verify_hid.py` pins each header by revision and SHA-256, regenerates the selected field IDs, event bits, phases and volume usages in memory and rejects differences in CI.

## Contact lifecycle

The portable engine owns bounded slots keyed by digitizer path index. Preserve both index and identity. An index can be reused. The hand and finger records carry different masks. A change bit is not a state bit. Read touch, range and cancellation explicitly. Validate the entire collection, count, finite fields, timestamps and unique paths before changing the event or committing state. Ignore optional zero/unavailable measurements as evidence where the hardware cannot distinguish them.

* **Stock** passes the original reference, original arguments and return unchanged. Keep enough bookkeeping for a mode change with fingers down.
* **Pending** stores the original down position and attributes. No child is visible while pending. Admission emits a down at that original position, preserving an edge start, followed by the current motion or terminal sample when needed. A passing short tap produces two ordered events, even when the first opportunity to decide is lift.
* **Visible** is the only state that can emit moves, an up or a cancel. A visible contact that turns into water emits one cancel. A cancelled or rejected contact stays hidden through its physical lift. A new index generation cannot inherit visibility.
* **Quarantined** absorbs physical remainders, including contacts spanning the end of calibration or disabling the filter. Fresh contacts can start normally. Single-finger selection scores the whole cohort before selecting one winner. An active winner keeps its stream until lift or cancellation.
* A parent cancel, a lost terminal reported by an empty hand, a reused index and a recording starting mid-gesture require termination of the affected visible paths. A timer handles silent holds, missing reports and calibration expiry independently of the next hardware sample. Activation of recording cancels any existing visible paths before swallowing touches.
* Mixed frames remove only invisible paths and rebuild hand position, touch, range, phase, event mask and cumulative child mask from visible paths. Hidden edge bits must not leak into the parent. Empty output consumes the report. Delayed and recovery events use the saved original IMP and sender/dispatcher context on the HID event execution path. They never go through global injection or a second classifier.
* Use fixed-size storage and a reserve of prebuilt, single-use IOHID collections for extra transitions. Replenish off the input path. Do not recycle an object already handed downstream. Ordinary reports need no new event objects. No disk I/O, formatting, allocation or routine logging in the HID callback. Rate-limit diagnostics for failure cases.

A malformed input must pass through unchanged. If the corrupt report provides no trustworthy identity or termination, perfect reconstruction is impossible. Fail open, report the problem and recover at a stream boundary. The integrity invariant applies to well-formed input and all transitions generated by Aquaman. No tweak can guarantee that an upstream driver supplies an end or that a private API never changes.

### Delivery and the event reserve

The engine emits at most **three whole hands** in a fixed order. An old identity can require cancellation, an accepted group needs a begin, and the visible group can need current motion or lift. A physical report supplies the current hand in place, so at most two synthetic frames are needed there. A timer can need all three. `AQExtras` and the delivery array share a compile-time limit. A second bounds check guards the actual write. The saved original implementation, host, sender and dispatcher are retained for delivery outside the state lock. Times increase strictly across deferred frames, with a gap up to 8 ms when space permits. A release with no valid position reuses the last coordinates and path identity.

The reserve has 24 one-finger shells, 12 two-finger shells and five of every size from 3 through 12. Each shell is a hand with all child objects already attached. A serial producer fills empty slots and publishes them with release ordering. The sole consumer runs under the input lock and takes ownership atomically. It releases the local hand after downstream delivery. A different object fills the slot. No downstream object is reused.

Before admitting a new group, budget two hands at the new size for begin and catch-up, one at the size of any preceding cancellation, and one spare at **every** size from 1 through the new size. A cancellation can spend a smaller shell before a larger group starts. Counting that extra use prevents the last spare disappearing if the group shrinks. If capacity is short, suppress the new candidates through lift, preserve existing gestures and report the shortage once. This is independent of the spray scoring rule. Tests exercise every combination of sizes, simultaneous expiration and admission on a timer, and 256 full spray bursts during a swipe with no refills.

## Classification and units

Timing is monotonic in milliseconds. Measure motion in normalized screen coordinates, adjusted for screen aspect when estimating distances and gravity. Track path length, displacement, radius extrema and means, minor radius, optional quality/density/irregularity, motion speed variance and alignment to screen-plane gravity. Project physical gravity into the portrait sensor coordinates used by HID. A flat phone or stale gravity sample supplies no directional evidence.

1. Reject implausibly tiny or broad contacts. Leave headroom for wet fingers. Optional signal fields contribute only when present.
2. Reject very short pulses and penalize restarts near a recent blink. Remember confirmed stationary drops in a bounded expiring table.
3. Default hold is 80 ms. Require finger evidence before exposing a sustained contact. A lift before the hold can qualify as a tap using its entire short history. Do not let an immobile droplet through simply because time elapsed.
4. A stable radius and near-zero jitter over time indicate a stationary drop. A slow, straight, gravity-aligned track with low speed variance indicates running water. A faster accelerating swipe has different evidence. Suspect tracks remain pending until there is enough evidence to decide.
5. Count new paths across frames in a sliding time window. At three arrivals within 50 ms by default, raise the score needed for a new admission for a short interval. Compare candidates after processing the whole report. Use a stable tie-break.
6. All classification cutoffs have one shared settings definition. A size or trajectory indistinguishable from a finger can still get through. No software filter can recover a finger the controller never reports or undo a gesture that has already committed.

## Control plane, measurement and recovery

PreferenceLoader hosts the controls. Store durable settings in a mobile preference domain and reload with Darwin notifications. The volume sequence listens for non-repeated down edges, defaults to up then down within one second, and passes both keys to stock. SpringBoard supplies feedback and gravity. It never classifies or intercepts application touches. Notifications are wakeups. Re-read durable state, clamp values and bound recording requests so replay cannot leave touch locked.

Water and wet-finger recordings have separate, automatically expiring 15-second windows, even with Shower Mode disabled. A request carries a fresh UUID and timestamp. The daemon acknowledges the UUID and independently arms a timer off the logging queue. A frame can also end an expired recording. The configured shortcut stops capture and disables Shower Mode. An unacknowledged request is reported to the user.

Contact summaries include paths still down at timeout. For each label, up to 512 contacts contribute fifth percentile, median and 95th percentile measurements. Suggestions leave a margin around wet-finger measurements and can use gaps between the two profiles. Without reliable measurements, retain the current values. One-sided suggestions are provisional. The pane displays the proposed changes and requires Apply before changing thresholds.

The preference domain is `com.johnjailbreak.aquaman`. Its `.runtime` domain carries readiness, the active mode, the screen counter, faults and calibration acknowledgement. The `.request` and `.calibration` domains hold recording requests and summary profiles. Fresh pings distinguish a live daemon from a saved response. A thrown filter exception switches to bypass and clears the live ready flag.

Log the OS, targets and hook outcome at startup. Debug mode adds a bounded summary per completed contact. A 1,024-slot worker queue reserves space for control transitions. Faults are rate-limited by kind. The writer appends to `/var/mobile/Library/Logs/Aquaman.log` with a 512 KiB cap and truncates before an overflowing write. If a direct write fails, a rolling window of 32 sequence-numbered lines in `.relay` wakes SpringBoard. Its writer uses a persisted high-water mark in `.writer` to avoid duplicates. The relay is best effort under overload. Raw positions, key contents and app names stay out of the persistent data. No telemetry leaves the phone.

Host tests must replay valid and malformed streams, mixed contacts, timeouts, settings changes, quick taps, edge motion, water classes and calibration. Check package layout, control metadata, architectures and signing for both schemes. Physical classification, timing, gesture arbitration, sandbox access and injection on Dopamine need an iPhone test with a recovery path.

## Optional controls and live display

The [v0.1.0 release](https://github.com/JohnJailbreak/aquaman/releases/tag/v0.1.0) is the baseline for these additions. Keep the Control Center toggle in a separate bundle. [CCSupport's directory list](https://github.com/opa334/CCSupport/blob/60acdd5b60995c401d3127af716eaeb4831c92d2/Tweak.xm#L359-L369) adds the [jailbreak-relative module directory](https://github.com/opa334/CCSupport/blob/60acdd5b60995c401d3127af716eaeb4831c92d2/Defines.h). Only the module links ControlCenterUIKit. Use the same settings and the same daemon acknowledgement as the pane and hardware shortcut. A missing loader must have no effect on input or feedback.

SpringBoard requests a snapshot only while the user has opted into the live display and Shower Mode is active. Draw green for delivered contacts and red for rejected or revoked contacts. Pending contacts have no verdict yet. Pause during capture of a calibration profile. The window must remain non-key, touch-transparent and hidden during lock or screen capture.

Keep the entire sampling path outside the hook. A separate worker tries the existing input lock once, reads the bounded contact table and releases the lock before IPC. Skip a frame if busy. Sample completed paths briefly to make quick taps visible. A reused slot can overwrite an outcome between samples. Never change admission, timeout, stream ordering, or contact storage for the sake of a debug frame.

Use per-session Darwin notification state for compact display points. Only a random session identifier may enter a separate preference domain. Never put point values into preference dictionaries, files, notification names, clipboard diagnostics or logs. Reject stale or inconsistent frames and clear state on disconnect. This is local diagnostic IPC on a jailbroken device. Other privileged code on that device is outside the privacy boundary.

### Control Center and lock-state evidence

The [UI inventory](UI.csv) identifies both extracted frameworks in the five base builds listed above. The following methods were checked against the images' method records and class dumps. These are normal method calls and overrides. The single touch hook remains in BackBoard.

| Class | Selector | Encoding |
|---|---|---|
| CCUIToggleModule | `isSelected` | `B16@0:8` |
| CCUIToggleModule | `setSelected:` | `v20@0:8B16` |
| CCUIToggleModule | `refreshState` | `v16@0:8` |
| CCUIToggleModule | `iconGlyph`, `selectedIconGlyph`, `selectedColor` | `@16@0:8` |
| SBLockScreenManager | `+sharedInstanceIfExists` | `@16@0:8` |
| SBLockScreenManager | `isUILocked` | `B16@0:8` |

For independent comparison see the 17.0.3 runtime headers for [CCUIToggleModule](https://github.com/MTACS/iOS-17-Runtime-Headers/blob/d1d960dfaa4107765dd7fcf891e4967c0930d5fd/PrivateFrameworks/ControlCenterUIKit.framework/CCUIToggleModule.h) and [SBLockScreenManager](https://github.com/MTACS/iOS-17-Runtime-Headers/blob/d1d960dfaa4107765dd7fcf891e4967c0930d5fd/PrivateFrameworks/SpringBoard.framework/SBLockScreenManager.h). Reproduce the audit inside an empty build directory with the same restore URL as for the hook.

```sh
ipsw dyld extract "$URL" \
    /System/Library/PrivateFrameworks/ControlCenterUIKit.framework/ControlCenterUIKit \
    /System/Library/PrivateFrameworks/SpringBoard.framework/SpringBoard \
    --arch arm64e --objc --output .
ipsw --no-color class-dump -V --re --class '^CCUIToggleModule$' ControlCenterUIKit > CCUIToggleModule.h
ipsw --no-color class-dump -V --re --class '^SBLockScreenManager$' SpringBoard > SBLockScreenManager.h
# From the repository root
python3 tools/verify_hooks.py --ui /path/to/21A329
```

`AquamanModule.bundle` uses [CCSupport's documented 1×1 metadata](https://github.com/opa334/CCSupport/wiki). The only discovery path is `/Library/ControlCenter/Bundles` under the active jailbreak prefix. There is no load call in the other components or dependency on CCSupport. As an additional check, an instance created by a different scanner stays inert without [CCSModuleProviderManager](https://github.com/opa334/CCSupport/blob/60acdd5b60995c401d3127af716eaeb4831c92d2/Tweak.xm#L89), part of CCSupport's provider feature since 1.3. A tap writes just the enabled preference and posts the existing Darwin change notification. The module refreshes from daemon status and SpringBoard gives the same acknowledgement as for the volume keys. A module cannot override a recording.

### Snapshot transfer

The SpringBoard timer runs in the main run loop's common modes. It checks the lock method encodings, requires an existing unlocked manager and checks screen capture before showing markers. Missing lock information suppresses the display. Both banners and markers live in transparent windows that refuse key status and hit tests. The display converts the normalized portrait point from the main screen's fixed coordinate space to the marker view, including rotation.

1. A random UUID in `com.johnjailbreak.aquaman.viewer` names each session. This domain is excluded from copied diagnostics. A session change wakes the dedicated publisher queue. SpringBoard issues a pull stamped with monotonic uptime up to 30 times per second. No pulls are made while the display is disabled.
2. The worker checks freshness and uses a nonblocking try-lock. It samples the existing tracks only, excluding contacts that began before the session, stock input, calibration and bypass. A visible path is green. A hidden path is red. For up to 160 ms after lift, a free slot can still show whether a matching up was actually delivered. A revoked path remains red. This is a sampled display, so very short and immediately replaced paths can be missed.
3. After unlocking, the worker quantizes each position to 9 bits horizontally and 10 vertically. Two bits give the verdict. Each of six 64-bit state words holds two markers plus 22 bits of the request time. A separate header commits the full request time and occupancy mask last. The reader checks the header and time tags before drawing. A frame older than 150 ms, a future frame, a malformed word or a race clears the display.
4. Disappearing pairs are zeroed. Disconnect cancels registrations and clears the states. An independent expiry clears nonempty states if SpringBoard stops pulling. An IPC failure can only cost display frames. No per-report display branch, copy, allocation or notification is required, even while viewing. The only input-side interaction is a short read of up to 12 tracks by the worker.
