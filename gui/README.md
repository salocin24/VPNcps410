# VPNcps410 GTK GUI

This directory contains a small GTK 4 desktop interface written in C. It links directly to the existing `libvpn.so` backend and does not modify the backend source files.

## Features

- Dashboard with Connect/Disconnect, tunnel configuration, and live backend traffic counters.
- Peers page for configuring one IPv4 endpoint.
- Connection state is read from `vpn_is_running()`.
- Traffic statistics are refreshed once per second using `vpn_get_stats()`.
- Uses `vpn_init()`, `vpn_add_peer()`, `vpn_start()`, `vpn_stop()`, `vpn_cleanup()`, `vpn_get_peer_count()`, and `vpn_strerror()`.

## Build on Linux

From the repository root, build the backend library and GUI with:

```sh
make
make -C gui
```

Or run `make -C gui` by itself; it will ask the repository's top-level Makefile to build `libvpn.so` if the library is missing.

Required packages include a C compiler, `make`, `pkg-config`, and GTK 4 development headers/libraries. On Ubuntu/Debian, for example:

```sh
sudo apt update
sudo apt install build-essential pkg-config libgtk-4-dev
```

Run the GUI from the repository:

```sh
./gui/vpncps410-gui
```

The executable uses an ELF runtime search path to find `../libvpn.so` relative to the GUI executable.

## Backend constraints reflected in the GUI

This GUI intentionally uses only functions implemented in the supplied `vpn.c`:

- `vpn_init`
- `vpn_add_peer`
- `vpn_start`
- `vpn_stop`
- `vpn_is_running`
- `vpn_cleanup`
- `vpn_get_stats`
- `vpn_get_peer_count`
- `vpn_strerror`

The supplied backend declares but does not implement peer removal, peer status retrieval, or key generation. The existing `test_cli.c` creates a peer with a zero-filled public key, so this GUI follows that same setup and permits one peer. The GUI does not call the unimplemented declarations.

The peer endpoint shown in the interface is retained in the GUI process for display. The supplied API does not provide a working peer-status/listing implementation or persistent configuration, so peer data is not reloaded from the backend after restarting the application.

The backend currently transports plaintext packets; encryption is not implemented. The UI displays this limitation rather than implying that traffic is encrypted.

The backend's `tun_open()` creates/attaches the TUN interface, but the supplied code does not assign a tunnel IP address, bring the link up, or install routes. Those Linux networking configuration steps remain outside this GUI's existing backend API. A successful `vpn_start()` means the backend started its tunnel threads and UDP socket; it does not prove end-to-end traffic is routed successfully.

## Permissions and safety

The backend needs permission to open and configure `/dev/net/tun`. The existing CLI test is documented to run with `sudo`, but this GUI does not automatically request privileges or launch itself as root. Use the privilege/capability setup approved by the project team or Linux administrator. Do not run an untrusted GUI as root just to bypass permissions.

## macOS note

This is a Linux-targeted application because the backend uses Linux-specific TUN headers and `/dev/net/tun`. The GTK interface source may be portable, but this target links against the Linux `libvpn.so` and should be built and tested on Linux. Building the top-level backend with native macOS tools is not supported by the supplied sources.
