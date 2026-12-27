# wasm3

From <https://github.com/wasm3/wasm3>, commit 28ecb9af6d2040e474a70f7cb7f43666740141fb.

Only the interpreter is here, without its WASI, libc, tracing, snapshot and deterministic mode files. Local changes are marked with "PythonExtra":

- `m3_exec.h`: `op_Loop` calls `d_m3LoopYield()` on each iteration, so that AC/ON can interrupt a loop that makes no function call.
- `m3_core.c`: `m3_Yield()` can be replaced by a macro.
- `m3_host_none.h`: `m3_HostStackBase()` returns `d_m3HostStackBase()` if defined.

The configuration is in `../wasm3_port.h`.
