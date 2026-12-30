# blood-process

Linear job supervision and native process CPU and memory samples for Blood.

`process.start(cmd)` launches a noninteractive command with null stdin,
inherited output and stock Blood process-group ownership. It returns a linear
`Job`. Poll with `job.poll()` or `job.poll(wait_ns)` and consume with
`process.wait(move job)` or `process.abort(move job)`. Launching requires the
standard `std.sys.Process` service. It is not a detached daemon or sandbox.

`process.sample(pid)` reports one process's cumulative user and kernel CPU
nanoseconds and resident bytes, not descendant totals. It requires the separate
native `Accounting` service. `current.cpu_since(previous)` rejects inconsistent
birth markers, PIDs or decreasing counters; this is telemetry, not proof of
ownership. `None` is possible on exit or when access is denied. Linux uses
procfs; macOS and Windows paths use native OS APIs. CI exercises Linux.

## Use with stock Blood 0.0.28

In a fresh project, save this as `package.blood`:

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

Save this as `example.blood`, then run `blood pkg lock` and `blood test --frozen`:

```blood
namespace example

test "sample my process" {
    provide { process.Accounting } {
        let pid = std.os.current_pid()
        assert process.sample(pid) is .Some(s) && s.pid == pid
    }
}
```

## Develop

```sh
blood pkg fetch
blood check --frozen
blood lint --frozen
blood test --frozen
```

The dependency lock records package references; dependencies are not vendored.
