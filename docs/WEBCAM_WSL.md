# Using the laptop webcam when running under WSL

The laptop camera (HI556) is an Intel MIPI camera, not a USB device. WSL cannot
see it as `/dev/video*`, and `usbipd` cannot forward it. Instead, Windows
streams the camera and the app opens the stream as an ordinary network video
source.

## Steps

1. **Start the stream on Windows.** Double-click
   `scripts\stream_webcam_windows.bat`. If Windows Firewall asks about VLC,
   allow it on **both Private and Public** networks. WSL's virtual network
   counts as Public. Leave the VLC window open.
2. **Check the Windows host address from WSL:**
   ```bash
   ip route show default        # e.g. "default via 172.22.240.1 ..."
   ```
   If the address is not `172.22.240.1`, put the new one into
   `config/config.ini`, in the first entry of `source_paths`
   (`http://<address>:8080/webcam`).
3. **Run the app in WSL:**
   ```bash
   cd "/mnt/d/Main display C/Main_display_Spacex_C"
   ./build/main_display
   ```
   WEBCAM is source 0. With `default_source = internal` and no local camera,
   the app falls back to source 0, so the webcam opens at startup. It can also
   be chosen from MENU, then Video Source, then WEBCAM.

## If it does not show video

- **Run this test in WSL:** `ffprobe http://172.22.240.1:8080/webcam` (use your
  address). It should list one `mpeg2video` stream.
  - **"Connection refused" or a timeout:** VLC is not streaming, or the
    firewall is blocking port 8080.
  - **Stream is listed:** the app should open it too. Watch the banner and the
    `D` view.
- **VLC reports that the camera cannot be opened:** close any other program
  using the camera (Teams, Camera app, browser). Check the device name in VLC:
  Media, Open Capture Device, Video device name. If it is not `HI556`, change
  `CAMERA=` in the .bat file.
- **The address changed after a reboot:** repeat step 2. To avoid this, enable
  WSL mirrored networking (`networkingMode=mirrored` in
  `%UserProfile%\.wslconfig`, then `wsl --shutdown`). After that, use
  `http://127.0.0.1:8080/webcam`.

## Going back to SDI

In `config/config.ini` `[video]`, restore the two commented
`source_labels` / `source_paths` lines (SDI first).
