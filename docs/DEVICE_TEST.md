# Aquaman phone test

Use an iPhone 13 with iOS 17.0 **21A329** and Dopamine 3 for the first test. Install the **rootless** Deb ending in `_iphoneos-arm64.deb`. Follow [installation and recovery](../README.md#install-from-windows-or-an-iphone). Start dry and unplugged. Keep a way to start with tweak injection disabled. Avoid sensitive screens, calls, purchases and real credentials. Use a blank note, a long list and the Home Screen.

If input gets stuck, press and release **Volume Up**, then **Volume Down** within one second. Lift all fingers and dry the glass. If the shortcut fails, reboot into stock iOS and remove the tweak with injection disabled. Stop on a crash, an unexpected userspace restart or an unresponsive screen.

## 1. Prove the hook is live

1. Restart userspace after installation. Leave Shower Mode and the overlay off.
2. Open **Settings → Aquaman → Startup check**. Record the screen count. Close it, tap and scroll a few times, then reopen it. Expect a larger count, method checks marked `ok`, `IOKit=16/16`, `roundTrip=ok`, `hook=installed` and `routing=ready`.
3. With the mode off, type, tap, scroll, pinch and use the bottom and both top-edge gestures. Everything should feel like stock. If the count stays at zero, a method failed or the pane only has an old reply, leave the mode off and send the startup check first.

## 2. Test controls and touch endings on dry glass

| Action | What to look for |
|---|---|
| Turn Shower Mode on in Settings. Use Up then Down to turn it off and repeat to turn it on. | Each change has one banner and haptic. Buttons still change volume. The pane tracks the current state. |
| Change the order or window and try the new shortcut. Restore the one-second Up then Down default. | The old order or an expired pair does nothing. |
| If CCSupport is installed, add **Shower Mode** in Settings → Control Center. Toggle there, then with the shortcut. | The cyan droplet and the pane agree. Without CCSupport the pane and buttons still work. |
| Enable **Live contact overlay** with **Contact logging** off. Drag, tap quickly and type harmless sample text. Rotate the phone and repeat in a rotating app. | Accepted points have a green dot and ring. Positions follow the finger without blocking taps or moving the keyboard focus. A passing tap fires once. |
| While scrolling with one finger, drag a second finger. Lift both. Repeat with Single finger off and pinch. | With Single finger on, the second plausible touch turns red and the first stream continues. With it off, two deliberate fingers can work. Neither action leaves a held button or moving list after lift. |
| Try a deliberate Home swipe, then Control Center and Notification Center. Toggle Shower Mode off via the buttons during a drag. Lift fully and tap again. | Correct edge action, no stuck gesture, no stray tap from a previously hidden contact. |
| Lock and unlock. Start and stop screen recording only on a harmless screen. Disable the overlay. | No dots while locked, captured or disabled. The overlay resumes only if enabled and filtering. |

## 3. Calibrate and try wet input

1. Confirm the shortcut works. Follow [the full calibration steps](../README.md#calibrate-for-your-screen). Turn on **Contact logging**. Record water alone for 15 seconds, then a damp finger on clean glass for 15 seconds. Do not deliberately immerse or spray the phone. Water resistance is not guaranteed. Skip any exposure that could damage it.
2. Verify the countdown blocks input and expires even without further touches. A finger held across expiry must stay suppressed until lift. Record each count and the suggested changes. If possible, collect more than three contacts of each kind. Save the copied report before applying suggestions.
3. Tap **Apply suggested thresholds**. With Shower Mode on, compare a damp finger’s taps, repeated letters, scrolling, fast swipes and the Home gesture against your dry baseline. Check a pause, a long press and a slow downward drag.
4. During any safe water exposure, note which patterns occurred, such as isolated drops, a moving trail, spray or a film. Observe the blank note and all three gesture edges without touching. Look for unexpected text, taps, scrolling or panels. During mixed input, try a swipe through several contacts. Every visible action should stop after lift or cancellation.
5. Dry the screen. Turn off logging, the overlay and Shower Mode. Check stock input again.

## 4. Send a short, time-matched report

Use **Settings → Aquaman → Copy calibration and settings** after the test. In Filza open **`/var/mobile/Library/Logs/Aquaman.log`** and save the relevant lines before the 512 KiB file restarts. Review everything for sensitive information. Send the copied report, the matching log excerpt and the following notes. If there was a crash, include a redacted Aquaman or backboardd crash report. There is no automatic upload.

```text
Aquaman version and package filename
Device, iOS build, jailbreak and CCSupport version if installed
Screen protector, orientation, dry / damp finger / drop / stream / spray / film
Startup check and the two screen report counts
Water count, wet-finger count, suggested values and whether Apply was used
Local time with time zone or log timestamp for each trial
Intended action, actual result, marker color, and whether it stopped after lift
Whether switching off fixed it and whether the hardware shortcut worked
```

A few labeled successes alongside each failure help separate a bad threshold from the controller missing a contact entirely. For an offset marker, say which part of the screen you touched and which way the phone was rotated. No recording of personal input is needed.
