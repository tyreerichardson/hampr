# Changelog

## v0.3.0

- First stable MVP release, distributed as an installable macOS ARM64 archive with a SHA-256 checksum, docs, and example configuration.
- Valid tasks start a detached daemon on demand. The CLI also supports explicit startup, daemon and queue status, and graceful shutdown.
- Concurrent startup is serialized. The daemon can recover stale sockets and retains ownership until active and queued tasks finish.
- Task output is written to a private background log. Startup preserves that log redirection even when the CLI is launched with closed standard streams.
- Added Debug and Release regression coverage for configuration, IPC, task execution, FIFO scheduling, startup, and shutdown.

## v0.2.0 (prerelease)

- Introduced a single-worker FIFO queue and continued accepting tasks while the worker executed.
- Added `hampr daemon stop` to drain the queue and shut down gracefully.

## v0.1.0 (prerelease)

- Introduced a C++17 task runner with project-local `config.hampr` files.
- Established the `hampr` and `hamprd` split, with serialized requests over a Unix domain socket.
