# blood-process

Linear child-process job supervision and native OS CPU/memory accounting for [Blood](https://github.com/anomalyco/blood) `0.0.28`.

## What this adds over upstream Blood

Upstream Blood's `std.sys.Process` provides `spawn_io` and `IoChild` for spawning commands, but does not enforce linear child-process ownership or provide cross-platform per-PID CPU time and resident memory (RSS) telemetry with PID-reuse protection.

`blood-process` adds two focused capabilities:

- **Linear job supervision (`Job`)**: wraps a noninteractive command (`stdin: .Null`, inherited stdout/stderr, `own_group: true`, `reset_sigpipe: true`) in a `linear struct Job` that the Blood type checker guarantees is consumed exactly once via `process.wait(move job)` or `process.abort(move job)`, with nonblocking or timed status checks via `job.poll(wait_ns)`.
- **Native per-process accounting (`Accounting`, `sample`, `Sample.cpu_since`)**: queries one process's OS-specific birth marker, cumulative user/kernel CPU nanoseconds, and resident memory bytes via ~85 lines of platform C (`usage.c`). `cpu_since(prior)` rejects PID mismatches, birth-marker changes (PID reuse), and non-monotone counters.

| OS | Native accounting backend (`usage.c`) |
| --- | --- |
| Linux | `/proc/<pid>/stat` (`utime`, `stime`, `starttime`, `rss` × `sysconf(_SC_PAGESIZE)`) |
| macOS | `proc_pidinfo(..., PROC_PIDTASKALLINFO)` + `mach_timebase_info` |
| Windows | `OpenProcess` + `GetProcessTimes` + `GetProcessMemoryInfo` (`WorkingSetSize`) |

## Quick start (Blood 0.0.28)

Save as `package.blood`:

```blood
Package {
    name: "example"
    toolchain: "0.0.28"
    test_caps: [.Process]
    deps: [
        Dep { name: "process", source: .Git { url: "https://github.com/zachgrayio/blood-process.git", tag: "v0.1.0" }, caps: [.Process], allow_ffi: true }
    ]
}
```

Save as `example.blood`, then run `blood pkg lock` and `blood test --frozen`:

```blood
namespace example

test "sample the current process and supervise a short job" {
    provide { process.Accounting, std.sys.SystemProcess } {
        let pid = std.os.current_pid()
        let .Some(before) = process.sample(pid) else { assert false; return }
        let .Some(after) = process.sample(pid) else { assert false; return }
        assert after.cpu_since(before) is .Some(_)

        if !(std.os.target() is .Windows) {
            let cmd = std.sys.command("sh")
            cmd.args = ["-c", "exit 0"]
            let job = process.start(cmd)?
            let exit = process.wait(move job)?
            assert exit is .Code { code: 0 }
        }
    }
}
```

## API overview

| Symbol | Purpose |
| --- | --- |
| `Job` (linear) | Owned noninteractive child process in its own process group. |
| `start(cmd: std.sys.Command) -> Job` | Launch command with null stdin, inherited output, and `own_group: true`. |
| `Job.pid() -> u32` | Child OS PID. |
| `Job.poll(wait_ns: u64 = 0) -> Option<std.sys.Exit>` | Nonblocking check (`0`) or bounded wait (`wait_ns > 0`). |
| `wait(move job: Job) -> std.sys.Exit` | Consume `job` and wait for process exit. |
| `abort(move job: Job)` | Consume `job` and terminate/reap the child process group. |
| `Accounting` | Shareable `extern service` for OS process telemetry. |
| `sample(pid: u32) -> Option<Sample>` | Snapshot `{ pid, birth, user_ns, kernel_ns, resident_bytes }` for one process (`.None` if absent/denied/unsupported). |
| `Sample.cpu_since(prior: Sample) -> Option<u64>` | Elapsed user + kernel CPU nanoseconds between two observations of the same process instance. |

## Scope & limits

- `start` is for noninteractive child supervision, not detached daemons or sandboxing. Output is inherited, not captured into pipes.
- `sample(pid)` reports **only that single process**, not descendant totals. `birth` is an OS-specific identity marker, not a wall-clock timestamp; `Sample` is telemetry, not an ownership or permission proof.
- CI currently exercises `ubuntu-24.04` (Linux); macOS and Windows native paths are maintained in `usage.c`.

## Development

```sh
blood pkg fetch
blood check --frozen
blood lint --frozen
blood test --frozen
```

`package.lock` records pinned package references; dependencies are not vendored.
