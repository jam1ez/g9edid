# g9edid

Keeps the Samsung Odyssey G9 (G93SD, EDID vendor SAM, product 0x773C) at native 5120x1440 @ 60 Hz
on this Mac, over the TS3 Plus + UGREEN USB-C to HDMI cable, without BetterDisplay.

## How it works
- `g9-5120x1440-RB-60Hz.bin`: the G9's original EDID plus a DisplayID block with a
  5120x1440 CVT-RB timing (469.00 MHz, 5280x1481 total, 59.977 Hz). All original modes kept.
- `g9edid`: applies or removes the override with Apple's private IOKit call
  `IOAVServiceSetVirtualEDIDMode(service, mode, edid)` (mode 1 = on, 0 = off).
- `setmode`: switches the G9 to a CGS display mode number (5120x1440 @ 60 is hidden from System Settings).
- `g9daemon`: LaunchAgent `local.g9edid.daemon`. Every 10 s and on display changes it reapplies the
  override if missing, then selects 5120x1440 @ 60 after the override is applied or the G9 reconnects.
  It does not override a resolution you pick yourself while the G9 stays connected.
- Log: `~/Library/Logs/g9daemon.log`. Original EDID backup: `g9-original.bin`.

## Build and install
    clang -O2 g9edid.c -o g9edid -framework IOKit -framework CoreFoundation
    clang -O2 setmode.c -o setmode -framework ApplicationServices
    clang -O2 g9daemon.c -o g9daemon -framework IOKit -framework CoreFoundation -framework ApplicationServices
    cp launchd/local.g9edid.daemon.plist ~/Library/LaunchAgents/
    launchctl bootstrap gui/$(id -u) ~/Library/LaunchAgents/local.g9edid.daemon.plist
    app/build.sh
The repo is expected at `~/Projects/g9edid` (the daemon and app read the EDID file from there).

## Menu bar app
`/Applications/G9 Display.app` (source in `app/`, rebuild with `app/build.sh`).
Shows resolution, override state, HDR state, the signal on the wire (bit depth, RGB or YCbCr 4:2:2,
SDR or PQ, BT.2020), daemon state, reapply counts and recent log events, with buttons to
switch resolution, reapply or remove the override, pause auto-keep and restart the daemon.
It is registered in Login Items (System Settings, General, Login Items).

## Pause it
    touch ~/Projects/g9edid/DISABLED       # daemon idles
    rm ~/Projects/g9edid/DISABLED          # resume

## Remove it completely
    launchctl bootout gui/$(id -u)/local.g9edid.daemon
    rm ~/Library/LaunchAgents/local.g9edid.daemon.plist
    # then untick "Open at login" in the app, quit it, and trash /Applications/G9 Display.app
    ~/Projects/g9edid/g9edid off           # or unplug and replug the G9 cable

## HDR
HDR works at 5120x1440 @ 60. macOS sends 10-bit YCbCr 4:2:2, PQ, BT.2020. 10-bit RGB needs 553 MHz of
active pixel rate; this HDMI 2.0 path allows 497.66 MHz (MaxActivePixelRate), so macOS falls back to 4:2:2.
An HDMI 2.1 cable is needed for 10-bit RGB.

## Caveats
- Uses undocumented Apple APIs; a macOS update can break it.
- Don't run BetterDisplay's EDID override for the G9 at the same time.
