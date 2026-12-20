# BitTorrent Client

A Linux C++17 client for downloading BitTorrent v1 torrents.

## Usage

From the repository root, build with CMake, a C++17 compiler, and the OpenSSL development libraries.

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/torrent /path/to/file.torrent
```

Pass the path to a local `.torrent` file as the argument. Quote paths that contain spaces. Downloaded files are saved in the current directory. To resume, stop the client with Ctrl+C and rerun the same command from the same directory.

Request settings are defined in [download_config.h](app_v2/download_config.h). Set `TORRENT_REQUEST_WINDOW` to override the default number of outstanding requests per peer.

## Features

- Lightweight Linux client with a 188 KiB x86-64 release executable.
- Single-file and multi-file BitTorrent v1 downloads.
- Tracker discovery, nonblocking TCP connections, and BitTorrent handshakes with info-hash validation.
- Two epoll workers that download blocks from multiple peers in parallel.
- Rarest-first selection for new pieces, with priority for finishing active pieces.
- Capped per-peer request queues and automatic release of unfinished requests when a peer disconnects.
- SHA-1 piece verification before writing, verification of existing files when resuming, and automatic exit after completion.
- Live download rate, per-peer rates by socket FD, elapsed time, and ETA.
