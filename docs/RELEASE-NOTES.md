# firmftp v1.4.0

## What's new

- **Transfers** shows progress, speed, estimated time remaining for downloads
  with a known size, and recent file results. Tap a connection or select it
  with Up/Down and press A to disconnect just that client.
- **Power off** asks for confirmation if transfers are active. Choose Cancel
  to let them finish.
- **Login details → QR code** shares the FTP address and port. To include
  credentials, choose **Show password → QR with login**. The private code
  expires with the original 30-second reveal. Your scanner may keep a copy
  in its history.
- **Save settings** applies the timezone, screen log size, file logging and
  rotation limits without restarting. Lowering retention can remove older
  firmftp logs when the new limits take effect.
- **General → Screen off** controls the idle timeout. By default the screens
  dim for the last 15 seconds of a five-minute timeout. Closing the lid turns
  off both backlights. FTP keeps running in either case.
- Configuration errors and failed file operations now give more specific
  guidance. FTP replies retain numeric operation and result codes.
- In the **debug build**, Server → Diagnostics adds stack and heap usage,
  fragmentation indicators, application and rendering times, SD operation
  latency and network buffer usage to the snapshot.

## Installation and rollback

On v1.3.0 or v1.3.1, use **Server → Check for updates**. On v1.2.0 or earlier,
copy `firmftp-v1.4.0.firm` to `sd:/luma/payloads/` via FTP or SD, power off
safely, then select it in Luma. Those older updaters cannot load the memory
layout introduced in v1.3.0.

Existing settings work without migration. Keep your previous payload and INI
for rollback. After saving settings in v1.4.0, restore the previous INI or
remove `screen_timeout_seconds` before launching an older build.
