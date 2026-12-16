# How Hampr starts its daemon

Start with [the client](../src/client.cpp), then follow [the launcher](../src/daemon_start.cpp) into [the daemon](../src/daemon.cpp). Run each exercise as a separate C++17 program in a temporary directory. Use a private socket path and your own lock files so the exercises can run alongside Hampr.

## Lifecycle

```mermaid
sequenceDiagram
    participant A as First hampr CLI
    participant B as Concurrent hampr CLI
    participant S as Startup lock
    participant O as Ownership lock
    participant D as hamprd
    participant W as Worker
    A->>D: Try the Unix socket
    alt Daemon is listening
        D-->>A: Connection accepted
        A->>D: Send one task request
        D->>W: Enqueue task
        D-->>A: Acknowledge submission
    else Listener unavailable
        A->>A: Validate task or accept explicit start
        A->>S: Acquire startup lock
        B->>S: Try startup lock
        S-->>B: Busy
        B->>D: Retry connection until deadline
        A->>D: Retry connection under startup lock
        A->>O: Probe ownership if still unavailable
        alt Daemon already owns the endpoint
            A->>D: Wait for a listener without spawning
            Note over A,D: A draining daemon keeps ownership. The CLI can time out.
        else No listener or owner
            A->>D: Spawn into a new session with redirected streams
            D->>O: Acquire ownership lock
            D->>D: Check any leftover socket, then bind and listen
            D-->>A: First successful connection
            D-->>B: First successful connection
            A->>S: Release startup lock
            A->>D: Submit task once or confirm explicit start
            B->>D: Submit its own task once or confirm explicit start
            D->>W: Enqueue accepted tasks in order
        end
    end
    A->>D: daemon stop
    D-->>A: Acknowledge stop request
    D->>D: Close listening socket
    B->>O: Probe ownership after failed connect
    O-->>B: Ownership held during drain
    W-->>D: Finish active and queued tasks
    D->>D: Join worker and remove socket
    D->>O: Release ownership
```

A successful connection is the readiness check. The CLI hands that same connection to the request path and sends the task once. An acknowledgment means the daemon accepted the submission. If the connection breaks after sending starts, acceptance may be unknown and Hampr does not resend the request.

## 1. RAII and resource ownership

**Problem and mechanism.** A file descriptor is a process-local integer that refers to an open kernel resource. C++ destroys scoped objects on normal scope exit and during exception unwinding. A destructor can close the descriptor at both exits.

**In Hampr.** `Descriptor` in [the launcher](../src/daemon_start.cpp) owns startup lock, log, and input descriptors. `DaemonSocket` in [the daemon](../src/daemon.cpp) closes the listener, removes the socket path it bound, and releases the ownership descriptor last. A missing cleanup path could leak descriptors or retain the lock after a startup error.

**Exercise.** Write a descriptor owner and use it in a function with two early returns. Verify that both paths close a temporary file.

## 2. Deleted copy operations

**Problem and mechanism.** Copying an integer descriptor in C++ does not duplicate its kernel reference. Declaring a copy constructor or copy assignment operator `= delete` makes that operation a compile-time error.

**In Hampr.** The launcher's `Descriptor` deletes both operations. Two owners of the same descriptor could close it twice. If the OS reused that number between closes, the second close could affect an unrelated file.

**Exercise.** Make a descriptor owner noncopyable. Try copy construction and assignment, then verify both fail at compile time.

## 3. Anonymous namespaces

**Problem and mechanism.** Implementation names can collide across source files. An anonymous namespace gives its members internal linkage so other translation units cannot link to them by name.

**In Hampr.** [The launcher](../src/daemon_start.cpp) keeps `Descriptor`, `launchDaemon`, and `waitForDaemon` private to their source file. [The daemon](../src/daemon.cpp) does the same for `DaemonSocket`. Public helper names could collide or become dependencies unintentionally.

**Exercise.** Compile and link two source files that each define a different internal function named `probe`. Call each through a separately named public function.

## 4. Monotonic clocks and deadlines

**Problem and mechanism.** Startup retries need a limit based on elapsed time. A monotonic clock does not go backward when the wall clock is adjusted. Compare the current time with a deadline computed once so repeated attempts share one time budget.

**In Hampr.** [The launcher](../src/daemon_start.cpp) uses `std::chrono::steady_clock`, a five-second readiness deadline, and short sleeps between attempts. Resetting the deadline on each attempt could turn a failed launch into an indefinite wait.

**Exercise.** Poll for a file to appear. Return successfully when it does and fail after a single monotonic deadline when it does not.

## 5. Process creation with posix_spawn

**Problem and mechanism.** The launcher needs to run another executable with a particular argument list and descriptor layout. `posix_spawn` accepts the program, arguments, environment, spawn attributes, and ordered file actions. It returns an error number on launch failure and reports the new PID on success.

**In Hampr.** `launchDaemon` resolves the adjacent `hamprd` binary and passes it directly to `posix_spawn`. This avoids needing a shell to interpret the executable path. Successful creation alone gives no assurance that the daemon has bound its socket.

**Exercise.** Spawn a program whose path contains a space. Distinguish a launch error from the exit status of a child that started successfully.

## 6. Sessions and detachment

**Problem and mechanism.** A terminal controls a process session and can send hangup signals when it closes. On supported platforms, the spawn flag `POSIX_SPAWN_SETSID` starts the child in a new session with its own process group and no controlling terminal inherited from the CLI.

**In Hampr.** The launcher sets that flag and redirects all three standard streams. On macOS it also changes the daemon's working directory to `/`. Without detachment and redirection, terminal closure could affect the daemon or a pipe reader could wait for EOF while the daemon holds the pipe open.

**Exercise.** Spawn a timed child in a new session, send its output to a file, and demonstrate that it finishes after the launching terminal closes.

## 7. Descriptor inheritance and FD_CLOEXEC

**Problem and mechanism.** Open descriptors can survive an executable change. `FD_CLOEXEC` tells the kernel to close a descriptor when the new program takes over. This is a per-descriptor flag. macOS also supports a spawn policy that closes descriptors by default and allows explicit inheritance.

**In Hampr.** [Socket and lock setup](../include/daemon_socket.hpp) uses `O_CLOEXEC` where available at open time. The daemon and CLI set `FD_CLOEXEC` on sockets, and the [macOS executor](../src/executor.cpp) passes only the task's standard streams across spawn. An inherited listener could keep a socket alive after shutdown, and an inherited lock descriptor could delay restart.

**Exercise.** Open a temporary file, spawn a helper that tests the descriptor, then repeat with close-on-exec enabled and compare the result.

## 8. Stream redirection with dup2

**Problem and mechanism.** Programs conventionally read from descriptor 0 and write to 1 and 2. `dup2(source, target)` replaces the target with a descriptor referring to the same open resource as the source. Spawn file actions apply these mappings in order before the executable runs.

**In Hampr.** [The launcher](../src/daemon_start.cpp) maps `/dev/null` to stdin and the append-mode log to stdout and stderr. The source descriptors are duplicated above 2 before the actions are installed. With closed parent streams, a new open could otherwise reuse a target descriptor and an earlier action could overwrite the source of a later one.

**Exercise.** Redirect a child's output and errors to one file. Repeat after closing two standard descriptors in the parent and verify both streams reach the file.

## 9. Interprocess locking with flock

**Problem and mechanism.** Separate processes need a shared way to claim resources. `flock` asks the kernel for an advisory lock on an open file. `LOCK_EX | LOCK_NB` requests exclusive ownership and returns promptly if a cooperating process already holds it. The kernel releases the lock when the owning open file description loses its last reference.

**In Hampr.** The CLI holds `daemon.sock.start.lock` while deciding whether to spawn. The daemon holds `daemon.sock.lock` through drain and socket removal. Lock files stay in place so contenders open the same inode. Deleting a held lock file could let another process create and lock a different inode under the same name.

**Exercise.** Start two independent programs that compete for one lock. Verify that one fails promptly and can acquire it after the owner exits.

## 10. File locks and mutexes

**Problem and mechanism.** Processes and threads have different sharing boundaries. Independent processes can open the same file and coordinate through a kernel-managed advisory lock. A `std::mutex` belongs to the process that allocated it and protects shared state used by threads in that process.

**In Hampr.** File locks coordinate CLI processes and daemon ownership. `DaemonState::queueMutex` protects the in-memory queue and worker state shared by the daemon's request thread and worker. Using a separate ordinary C++ mutex in every CLI would leave the startup race in place. Omitting the queue mutex would allow data races.

**Exercise.** Write two programs that coordinate through a lock file. In one program, add a shared in-memory queue protected by a mutex and explain the boundary each lock covers.

## 11. Blocking and nonblocking sockets

**Problem and mechanism.** A blocking socket call can wait inside the kernel. Nonblocking mode asks it to return when it cannot complete immediately. The caller can then decide when to retry or how long to wait.

**In Hampr.** `connectToDaemon` enables `O_NONBLOCK` during connect and restores blocking mode for framed request and response I/O. Socket timeouts bound individual reads and writes. A blocking connect could delay startup beyond the intended readiness wait, and nonblocking framed I/O would need explicit handling of partial reads and writes that would block.

**Exercise.** Write a local Unix socket client that compares a blocking read with a nonblocking read when its server sends no data.

## 12. I/O multiplexing with poll

**Problem and mechanism.** A nonblocking call can report that it is still in progress. `poll` sleeps until one of the requested descriptors is ready, an error occurs, or its timeout expires.

**In Hampr.** If connect returns `EINPROGRESS`, [the launcher](../src/daemon_start.cpp) polls the socket for `POLLOUT` for a bounded interval. A busy loop could waste CPU, while an unbounded wait would prevent an informative startup failure.

**Exercise.** Poll the read ends of two pipes with a timeout. Have a child write to one and report which pipe became readable.

## 13. Socket errors with getsockopt

**Problem and mechanism.** A socket becoming ready after nonblocking connect can represent either completion or failure. Reading `SO_ERROR` with `getsockopt` retrieves the pending socket error. A value of zero indicates no pending error.

**In Hampr.** `connectToDaemon` uses `SO_ERROR` after polling, so a failed connection does not count as daemon readiness. Treating every readiness event as success could send a request on an unusable socket.

**Exercise.** Build a nonblocking connector that prints both the readiness event and `SO_ERROR`. Exercise it against an available endpoint and an unused endpoint.

## 14. Child lifecycle and waitpid

**Problem and mechanism.** A child that exits leaves a kernel status record until its parent reaps it. `waitpid(pid, ..., WNOHANG)` returns promptly. A result of zero means the child is still alive, and the child's PID means an exit status was collected.

**In Hampr.** The startup loop checks for an early daemon exit while it waits for readiness. After successful detachment the CLI exits and the OS reparents the continuing daemon. The [executor](../src/executor.cpp) waits for each task shell and retries `waitpid` after interruption. Missing waits would leave unreaped task children while the long-running daemon stayed alive.

**Exercise.** Spawn a child that exits with code 7. Poll with `WNOHANG`, reap it, and verify that the collected status represents normal exit with code 7.

## 15. Platform-specific conditional compilation

**Problem and mechanism.** Headers, symbols, and extension flags vary across OSes and SDK versions. Preprocessor guards choose source code before compilation, so the compiler only sees declarations and extensions for the selected target.

**In Hampr.** [The launcher](../src/daemon_start.cpp) uses macOS executable lookup and chooses the chdir spawn action based on the deployment target. Guards select available detach and descriptor-inheritance flags. The packaged release targets macOS on Apple silicon. Compiling an unavailable branch could cause a compile failure or a binary that links against symbols missing on the target OS.

**Exercise.** Build one small program with two implementations selected by a macro. Compile both choices and verify their behavior independently.
