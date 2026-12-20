# BitTorrent Client

A Linux C++17 BitTorrent v1 download client with nonblocking TCP, two epoll workers, and shared piece scheduling. It downloads blocks from multiple peers in parallel, verifies SHA-1 piece hashes before writing, and resumes by checking files already on disk.

## Build and run

Requires Linux, a C++17 compiler, and OpenSSL development headers and libraries.

```bash
cd app_v2
g++ -std=c++17 *.cpp -pthread -lssl -lcrypto -o torrent

curl -fL https://archive.org/download/BigBuckBunny_124/BigBuckBunny_124_archive.torrent \
  -o BigBuckBunny_124_archive.torrent
./torrent BigBuckBunny_124_archive.torrent
```

Files are written relative to the current directory. Stop with Ctrl+C and rerun the same command to verify and reuse completed pieces. The client prints `Download complete` and exits after verifying the entire torrent. The [Big Buck Bunny archive torrent](https://archive.org/details/BigBuckBunny_124) is the multi-file test fixture.

## Download architecture

- **Tracker and peer handshake.** Tracker discovery supplies peer endpoints. The client establishes nonblocking TCP connections, exchanges BitTorrent handshakes, and checks the peer's info hash.
- **epoll workers and parallel downloads.** A connection loop handles pending TCP connects and hands established peers to two epoll workers. The workers handle peer messages, queue block requests, and feed the shared PieceManager.
- **Rarest-first piece selection.** PieceManager prioritizes available blocks from already-active pieces. When opening a new piece, it chooses the rarest available piece the peer advertises, using counts from connected peers.
- **Per-peer request cap.** Each peer tracks outstanding requests by piece and block, and can pipeline across pieces. Disconnecting releases its unfinished reservations for other peers.
- **Verification and file I/O.** PieceManager checks the assembled piece against the torrent's SHA-1 digest before writing it across file boundaries. Verified files are reused on startup, including when the entire torrent is already present.
- **Progress logging.** Startup logs the effective request settings and verified piece count. Transfer logs show elapsed time, aggregate and per-FD receive rates, active sending peers, and ETA.

## Resource and throughput model

Defaults are set in [download_config.h](app_v2/download_config.h). Rebuild to change block size. Set `TORRENT_REQUEST_WINDOW` to override the request count for a run.

| Setting | Default |
|---|---:|
| Request block size | 16 KiB |
| Outstanding requests per peer | 64 |
| Runtime request-window range | 1–256 |
| I/O workers | 2 |

The per-peer payload budget is **block size × request window**, or **1 MiB** by default. This bounds requested data in flight per peer. Process memory also includes active-piece buffers, socket buffers, and queued messages. Each active-piece buffer is sized to that piece.

At a fixed payload budget, 16 KiB blocks require one quarter as many request/reply pairs as 4 KiB blocks. For example, **4 KiB × 256** and **16 KiB × 64** both allow 1 MiB in flight. The larger blocks reduce message parsing and scheduler operations. The code currently caps outstanding requests per peer. Connection-wide limits and writable-socket idle polling remain areas for further resource tuning.

## Verified run

The 16 KiB × 64 configuration reached **5.33 MiB/s peak** on the 421 MiB Big Buck Bunny fixture. The fresh run verified **826 of 842 pieces** before stalling and was stopped at **191.36 s**. A restart reused the verified pieces and finished the remaining 16 in **38.86 s**, with exit status 0. Combined client runtime was **230.22 s**, excluding time between runs. These observations describe one public-swarm run.

```text
Startup check: 826/842 pieces verified on disk
Download complete | 842 pieces verified | 441396871 bytes verified on disk
Exit status 0 | Elapsed 38.86s
```

For a configuration comparison, use the same build flags and torrent, a separate empty output directory for each run, and the same network conditions. Record block size, window, elapsed time, verified bytes, exit status, throughput and peak RSS. Keep interrupted and resumed phases visible in the results.
