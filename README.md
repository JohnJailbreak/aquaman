# Aquaman

**Shower Mode** filters likely water contacts on a jailbroken iPhone. One filter in `backboardd` decides what reaches apps, the keyboard, SpringBoard and system gestures. It starts **off**. The default volume shortcut works even if the screen is hard to use.

This is an experimental input filter. Its first device target is an **iPhone 13 on iOS 17.0 (21A329) with Dopamine 3**. The build and input replays can be checked on a computer. Real wet-screen accuracy, injection and gesture handling still need phone testing. Keep the phone unplugged around water. Software cannot protect hardware from liquid damage.

[Download the latest release](https://github.com/JohnJailbreak/aquaman/releases/latest) · [Phone test checklist](docs/DEVICE_TEST.md) · [GitHub Actions](https://github.com/JohnJailbreak/aquaman/actions/workflows/package.yml) · [Technical design](docs/DESIGN.md) · [Build guide](AGENTS.md)

## Install from Windows or an iPhone

1. Make sure you know how to start your jailbreak with tweak injection disabled for recovery. Begin with a dry screen. Remove older builds before switching jailbreak schemes.
2. Open a release and download **one** Deb from the table. Use the matching package manager architecture even on an arm64e phone. Both packages contain arm64 and arm64e code.

   | Jailbreak | Download ends in | Installed under |
   |---|---|---|
   | **Rootless, including Dopamine** | `_iphoneos-arm64.deb` | `/var/jb/Library/` |
   | Rootful | `_iphoneos-arm.deb` | `/Library/` |

3. You can check the file against the release’s `SHA256SUMS`. On Windows, run `Get-FileHash .\com.johnjailbreak.aquaman_0.2.0_iphoneos-arm64.deb -Algorithm SHA256` in PowerShell with the name of your download. Transfer the Deb to the phone if needed. An Actions artifact is a ZIP. Extract it first.
4. In Files, share the Deb to **Sileo**, review the package and confirm installation. In **Filza**, tap the Deb and choose **Install**. Sileo can resolve dependencies. Filza users should install them first. The package needs a `mobilesubstrate` provider, `preferenceloader` and `firmware (>= 16.0)`. Your jailbreak must allow tweak injection into `backboardd` and SpringBoard.
5. After installation or an upgrade, restart userspace using the jailbreak’s own controls so the new libraries load in both processes. Open **Settings → Aquaman → Startup check** before turning Shower Mode on. Later settings changes take effect immediately without a respring.

If the pane is missing, check PreferenceLoader and the package architecture. If the phone becomes hard to use, try the hardware shortcut first. If that fails, reboot into stock iOS. Re-enter the jailbreak with tweak injection disabled, uninstall Aquaman through Sileo, then restart userspace. Do not repeatedly kill `backboardd` to troubleshoot.

## Turn Shower Mode on and off

- Use **Settings → Aquaman → Shower Mode** or press and release **Volume Up**, then **Volume Down** within **one second**. The buttons keep their normal volume behavior. Long-press repeats do not count.
- Choose the reverse order, change the time window or disable the shortcut under **Hardware shortcut**. Keep the shortcut enabled until you have tested recovery.
- A short banner and a haptic indicate a mode change acknowledged by the daemon. Check the pane’s live status if you see neither.
- Single finger is on by default. Turn it off for pinch or multi-finger gestures. A new contact normally waits 80 ms. A plausible shorter tap is delivered at lift. This changes typing and swipe timing.

### Optional Control Center button

Starting with 0.2.0, if you have **CCSupport 1.3 or later** on a compatible jailbreak, open **Settings → Control Center**, find **Shower Mode** under More Controls and add it. On iOS 17 pull down from the top right and tap the droplet. The filled, cyan selection follows the mode acknowledged by backboardd. Changes made with the hardware shortcut or Settings also update the button. The toggle stays inactive during calibration or without a ready daemon.

The package works without CCSupport. Its loader discovers a separate 1×1 module when available. If the button is missing, check CCSupport compatibility and restart userspace after installing it. Other iOS versions may use a different editor or lack working third-party module support.

### See which touches passed

In **Settings → Aquaman → Diagnostics**, turn on **Live contact overlay**, then turn on Shower Mode. Logging can stay off. A **green ring with a dot** means accepted. A **red ring with a cross** means rejected or cancelled. Pending contacts stay invisible until the decision. Try a short tap and a slow drag. In Single finger mode, add a second finger while dragging the first.

The display requests up to 30 snapshots a second. A lifted contact can linger for 160 ms. A busy filter or rapid reuse of the same slot can skip a marker. The display pauses while the phone is locked, during screen recording or mirroring detected by iOS, and during calibration. It also stops whenever Shower Mode is off. Its switch stays saved across mode changes.

**Turn the overlay off before typing sensitive information.** Anyone looking at the screen can see where you touch. The tweak sends display points locally through temporary notification state. No raw coordinates go into preferences, log files or the copied report. A random session identifier is stored separately while connected. A privileged tweak on the same phone could observe the session.

## Check that filtering is live

Open **Startup check** twice after touching the screen. It requests fresh status. The number of screen reports since startup should increase. A saved report alone does not establish that the current daemon is running.

| What the pane shows | Meaning and next step |
|---|---|
| `iOS=17.0.0`, methods `=ok`, `IOKit=16/16`, `roundTrip=ok`, `hook=installed`, `routing=ready` | The OS and method checks passed, an in-memory test hand passed, and the hook replaced the expected method. Confirm the screen counter also increases. |
| Waiting for backboardd or Last saved startup check | No fresh reply. Check injection, preference access and that userspace restarted after installation. |
| `unsupported-OS`, `missing-class`, `missing`, `ABI-mismatch`, `roundTrip=failed`, `reserve=failed` or `routing=stock` | The filter is inactive. Keep the startup text and device build for diagnosis. |
| Ready with zero screen reports after several touches | The hook has not recognized a valid built-in screen report. Leave the filter off and send the startup text. |
| A malformed-report or reserve warning | Read the diagnostic line. An untrustworthy collection passes through. If the reserve gets low, new candidates can be suppressed to protect visible fingers. |

## Calibrate for your screen

1. Check the volume shortcut on a dry screen. Turn Shower Mode off, open **Settings → Aquaman**, and optionally enable **Contact logging**. Recording also works with the filter on.
2. Tap **Record water** and lift your finger. Wait for the countdown. For **15 seconds**, let only the water contacts you want to measure reach the screen. Keep your fingers off it. Start with the least exposure necessary and avoid ports.
3. During capture, the daemon blocks screen touches across the system. It ends the recording on its own timer even when there are no reports. The configured volume sequence ends it early and turns Shower Mode off. Lift any contacts still down, then look for the updated water count. An unconfirmed request is not a successful capture.
4. Clear water from the glass. Tap **Record wet finger**. During the next **15 seconds**, use one damp finger to make distinct taps, short drags, longer swipes and holds. Lift fully between contacts. Avoid stray drops in this sample.
5. Collect at least three contacts of each kind, preferably many more. **Results** shows counts and old → suggested values. A new recording replaces that label’s previous profile. One-label suggestions are provisional. Overlapping or missing measurements may produce no change.
6. Review the values, then tap **Apply suggested thresholds**. Nothing is applied automatically. Retest taps, typing, scrolling and a bottom-edge swipe before trying a wet screen. Use **Touch thresholds → Reset touch thresholds** to restore classifier defaults without erasing the profiles or changing the shortcut.

The phone keeps summary percentiles for up to 512 contacts per recording. The suggested limits use the wet-finger range with a safety margin, the gap between labels when there is one, and observed movement and radius variation. No training data leaves the phone automatically.

## Read and share diagnostics

In Filza open **`/var/mobile/Library/Logs/Aquaman.log`**. Startup checks, calibration totals and the first occurrence of each fault are logged even with contact logging off. If the daemon cannot open the file, SpringBoard tries to write the same summaries. The file starts over when a new line would exceed **512 KiB**. Copy it soon after reproducing an issue.

With **Contact logging** on, a completed contact during filtering or calibration adds one line. Here is a format example with illustrative numbers.

```text
1798500000.123 verdict=reject score=0.00 n=2 ms=12.0 major=0.700/0.700/0.700 minor=0.500/0.500/0.500 path=0.00000 distance=0.00000 excursion=0.00000 speed=0.0000 cv=0.0000 straight=0.0000 gravityCos=na q=-1.0000 density=-1.0000 irregularity=-1.0000 rules=small,pulse,score
```

- The first field is Unix time in seconds. `verdict` is `accept`, `reject`, `cancel`, `water` or `wet-finger`. The last two are labels. `score` is 0–100, `n` counts reports and `ms` is elapsed time.
- `major` and `minor` are minimum/mean/maximum touching radii in raw HID units. `q`, `density` and `irregularity` are means. A missing reading prints as −1. Optional zero values can be indistinguishable from absent measurements.
- `path` is cumulative travel, `distance` is start-to-end displacement and `excursion` is the farthest distance from the start. All are measured in screen widths. `speed` uses widths per second. `cv` is relative speed variation and `straight` is displacement divided by travel.
- `gravityCos` is 1 for directly downhill, 0 across gravity, −1 uphill or `na` when unavailable. `rules` lists evidence seen over the contact, including transient flags. For example, `flow` marks steady downhill motion, `spot` a remembered drop and `capacity` a shortage of spare events.

**For tuning**, send a short log excerpt with the matching time, the output of **Copy calibration and settings**, device model, exact iOS build, jailbreak version, screen protector, orientation and the water pattern. Say which action you intended, what actually happened, and whether disabling the mode fixed it. For an input interruption, include any relevant Aquaman or backboardd crash report after removing personal identifiers. The copy button puts settings, runtime status and both calibration profiles on the clipboard. Logs are separate. The diagnostics exclude raw touch positions, key contents and app names. Review timestamps and settings before sharing.

## Settings reference

Main controls and diagnostics appear on the first page. The remaining rows are in **Touch thresholds**. Tap a number to see its limits and default. Counts are whole numbers. Minimum sizes and speeds must be below their maxima. The shortest tap must fit within the hold and still times. One width means the short side of the physical screen. Raw sensor values can vary between phones.

<!-- settings:start -->

### Shower Mode

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Shower Mode | Off | switch | Off / On | Filter built-in finger input across the system. |
| Single finger | On | switch | Off / On | Select one contact at a time. Turn off to allow multi-touch. |
| Volume shortcut | Up then Down | order | 0–2 | 0 disables the shortcut, 1 is Up then Down, 2 is Down then Up. |
| Shortcut window | 1000 | ms | 150–4000 | Maximum time between the two volume presses. |

### Diagnostics

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Contact logging | Off | switch | Off / On | Log one summary per contact in Shower Mode and calibration. No raw coordinates. |
| Live contact overlay | Off | switch | Off / On | In Shower Mode show accepted contacts in green and rejected contacts in red. Independent of logging. |

### Timing

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Hold before admission | 80 | ms | 10–500 | Wait this long for finger evidence. Shorter taps are judged on lift. |
| Shortest tap | 28 | ms | 5–300 | Any shorter pulse is a blink. Must be no longer than the hold. |
| Blink memory | 180 | ms | 0–2000 | Remember short pulses and repeated taps near one spot. Zero disables blink memory. |
| Missing report timeout | 15000 | ms | 1000–120000 | Cancel a visible contact if the controller goes silent for this long. |

### Contact size

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Minimum major radius | 1.6 | HID radius | 0–100 | Smaller contacts look like droplets. Units are raw HID radius values. |
| Maximum major radius | 13 | HID radius | 0.1–200 | Larger contacts look like a sheet of water. Allow room for wet fingers. |
| Minimum minor radius | 0.8 | HID radius | 0–100 | Reject very narrow contacts when the minor radius is available. |
| Maximum minor radius | 11 | HID radius | 0.1–200 | Reject very wide contacts when the minor radius is available. |
| Minimum minor / major | 0.19 | ratio | 0–1 | A long, narrow streak has a low ratio. Zero disables this check. |

### Sensor evidence

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Minimum quality | 0.15 | HID quality | 0–1000 | Below this value lower the contact score. Missing fields are neutral. |
| Minimum density | 0.12 | HID density | 0–1000 | Below this value lower the contact score. Missing fields are neutral. |
| Maximum irregularity | 1.25 | HID irregularity | 0–1000 | Higher values lower the score when irregularity is available. |

### Stationary water

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Still time | 185 | ms | 20–3000 | After this long, a contact with stable position and radii is a droplet. |
| Position tolerance | 0.0012 | widths | 0–0.1 | Maximum excursion for a still contact, in screen widths. |
| Radius tolerance | 0.12 | HID radius | 0–10 | Maximum span in either radius for a still contact. |
| Spot radius | 0.026 | widths | 0–0.3 | Radius for blink and still-drop memory, in screen widths. |
| Spot memory | 6000 | ms | 0–120000 | Be stricter where a stationary drop was detected. |

### Running water

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Observation time | 110 | ms | 20–1500 | Observe aligned motion long enough to measure speed variation. |
| Minimum speed | 0.035 | widths/s | 0–10 | Slowest downhill stream, in screen widths per second. |
| Maximum speed | 0.85 | widths/s | 0.01–20 | Motion faster than this is usually deliberate. |
| Gravity alignment | 0.91 | cosine | -1–1 | Minimum direction cosine. 1 means exactly downhill. |
| Straightness | 0.94 | ratio | 0–1 | Minimum displacement divided by path length for a stream. |
| Speed variation | 0.24 | ratio | 0–3 | Maximum speed standard deviation divided by mean speed. |
| Speed intervals | 3 | intervals | 2–25 | Minimum measured intervals to confirm steady flow. Short downhill streaks may still be withheld. |
| Minimum tilt | 0.18 | g | 0–1 | Skip directional checks when gravity projects weakly onto the screen. |

### Spray

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| New contacts | 3 | contacts | 2–12 | At this many new paths in the window, require a higher score. |
| Arrival window | 50 | ms | 5–500 | Count arrivals across reports in this rolling window. |
| Strict period | 400 | ms | 0–5000 | How long to tighten admission after a burst. |

### Scoring

| Setting | Default | Unit | Allowed | Effect |
|---|---:|---|---|---|
| Admission score | 55 | points | 0–100 | Require this score as well as passing the hard rejection rules. |
| Retention margin | 16 | points | 0–100 | Allow this score drop during an accepted gesture to resist flicker. |
| Spray penalty | 25 | points | 0–100 | Extra score required during a burst. |
| Blink penalty | 25 | points | 0–100 | Lower the score on a restart. A still repeat after one accepted tap gets half the penalty. |
| Still-spot penalty | 22 | points | 0–100 | Score reduction near a remembered droplet. |
| Deliberate motion | 0.024 | widths | 0.001–0.5 | Excursion in screen widths that boosts a moving finger's score. |

<!-- settings:end -->

## Known limitations

- The version gate recognizes iOS 16.0–16.7, 17.0–17.7, 18.0–18.7, 26.0–26.6 and 27.0–27.3, subject to the live checks. It assumes patch releases within those ranges remain compatible. New families and unknown minor versions pass through. [Inspection records](docs/HOOKS.csv) describe firmware evidence. They do not certify a working jailbreak or real-world behavior on any device.
- A water contact can look exactly like a real finger. A wet film can suppress a finger before iOS ever receives it. Software cannot recover a finger the controller never reports. A cancel cannot undo a gesture already acted on. Never rely on Shower Mode to prevent a sensitive action.
- Slow downhill swipes and very still holds can be rejected. Gravity detection depends on orientation or accelerometer data. A flat phone or missing data limits running-water detection. A completely silent visible contact is cancelled after the missing-report timeout.
- The filter targets built-in direct finger input. Pencil, touchpads, external digitizers and separately addressed synthetic events are outside its scope. When switching off, a contact whose start was suppressed stays hidden until it lifts. Fresh touches follow stock routing.
- Corrupt upstream events pass through. A private API change, an injection exclusion or a sandbox rule can disable filtering, logging or feedback. Calibration and file access must be verified on the phone. No kernel driver or touch-controller firmware is changed.
- The Control Center module and live overlay are optional. If you see no markers, first check for increasing screen reports, an active mode, no recording in progress and working SpringBoard feedback. Use the [phone checklist](docs/DEVICE_TEST.md) to report a blank overlay or an offset after rotation.
