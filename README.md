# Hampr

Hampr is a C++17 command-line task runner for repeatable project commands. Put build, test, or run commands in a project's `config.hampr`, then submit them by name. A separately managed daemon executes tasks one at a time and keeps later submissions in a FIFO queue.

The v0.3.0 binary release is validated on macOS 26.6.2 on Apple silicon. Hampr uses macOS system libraries and `/bin/sh`. Commands in your configuration may require their own tools.

## Install from the release archive

From the directory containing the downloaded archive, extract it and copy it into a user-writable prefix. Set `prefix` to change the destination.

```sh
tar -xzf hampr-0.3.0-macos-arm64.tar.gz
prefix="$HOME/.local"
mkdir -p "$prefix"
cp -R hampr-0.3.0-macos-arm64/. "$prefix/"
export PATH="$prefix/bin:$PATH"
hampr --version
```

Add the `PATH` export to your shell startup file to keep it across sessions. The archive installs both executables under `bin` and includes the README, changelog, MIT license, daemon startup guide, and an example under `share/hampr`.

## Build and install from source

Use CMake 3.15 or newer and a C++17 compiler. Run these commands from the checkout.

```sh
cmake -S . -B build/release -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64
cmake --build build/release --parallel
ctest --test-dir build/release --output-on-failure
cmake --install build/release --prefix "$HOME/.local"
```

Use a separate build directory for development.

```sh
cmake -S . -B build/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/debug --parallel
ctest --test-dir build/debug --output-on-failure
```

From the built Release directory, `cpack -G TGZ` produces the binary archive.

## Start and stop the daemon

Run `hampr <task>` from your project directory. A valid task starts `hamprd` in the background if needed. You can also run `hampr daemon start` before submitting work. Startup waits up to five seconds for the daemon to accept connections. A daemon that is draining its queue keeps ownership until it exits, so retry startup after shutdown finishes.

The background daemon survives terminal closure and appends task output and diagnostics to `/tmp/hampr-$(id -u)/daemon.sock.log`. It uses the environment inherited when it starts. Run `hamprd` directly if you want to run it in the foreground and see task output in that terminal.

| Command | Behavior |
| --- | --- |
| `hampr --version` | Print the installed CLI version. |
| `hampr <task>` | Submit a named task from the current project. |
| `hampr daemon start` | Start the daemon in the background, or confirm the existing daemon is available. |
| `hampr daemon status` | Report whether the daemon is available and what the worker is doing. |
| `hampr queue status` | Show whether the worker is busy and how many tasks are waiting. |
| `hampr daemon stop` | Stop accepting requests, drain the queue, and exit. |

A successful task submission means the daemon accepted the task. The task's eventual exit status is logged by `hamprd`. Invalid commands, unavailable daemons, and rejected submissions exit with status 1. Status and stop commands never start the daemon. If the connection drops after submission, the CLI reports that it could not confirm acceptance and does not resend the task.

## Configure a project

Create `config.hampr` in the directory where you run `hampr`. The daemon reads that directory's file and runs the selected command there, regardless of its own working directory.

```ini
hello=printf 'Hello from Hampr\n'
build=cmake --build build
test=ctest --test-dir build --output-on-failure
```

Write one `name=command` per line. The first `=` separates the exact task name from the shell command. Blank lines are allowed. Keep names unique, avoid spaces around the separator, and quote shell arguments as you would in `/bin/sh`. Comments and multiline commands are unsupported. Treat a configuration file like a shell script and submit tasks only from projects you trust.

## Queue behavior and limitations

- One daemon runs per user. The worker executes one task at a time in the order the daemon accepts requests. Queue status counts waiting tasks separately from the current task.
- The queue lives in memory. Forced termination can lose queued work. The next daemon startup recovers the stale socket automatically.
- Use `hampr daemon stop` for graceful shutdown. The CLI acknowledges the request, then the daemon drains active and queued work before exiting. A task that never exits can delay shutdown indefinitely.
- Task cancellation, persistent queues, task arguments, automatic log rotation, and output streaming to the client are outside this release.
- The daemon uses a private directory at `/tmp/hampr-$(id -u)`. If you ran a pre-release daemon, stop it using the matching old CLI before switching versions.

## Uninstall

While the binaries are still on your `PATH`, run `hampr daemon stop` if the daemon is running and wait for it to exit. Then remove the installed files from the prefix you used.

```sh
prefix="$HOME/.local"
rm -f "$prefix/bin/hampr" "$prefix/bin/hamprd"
rm -f "$prefix/share/hampr/README.md" "$prefix/share/hampr/CHANGELOG.md" "$prefix/share/hampr/LICENSE"
rm -f "$prefix/share/hampr/examples/config.hampr" "$prefix/share/hampr/docs/DAEMON_STARTUP.md"
rmdir "$prefix/share/hampr/examples" "$prefix/share/hampr/docs" "$prefix/share/hampr"
```

Your project files stay in place.

For an implementation walkthrough and C++ exercises, see the [daemon startup guide](docs/DAEMON_STARTUP.md).

## License

Hampr is distributed under the MIT License. See [LICENSE](LICENSE).
