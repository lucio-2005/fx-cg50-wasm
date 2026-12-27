# Instructions for AI tools

This is a native MicroPython module, written in C for PythonExtra+ on the CASIO fx-CG 50 calculator (SH4 processor). It runs WebAssembly programs with the wasm3 interpreter.

- `module.c` is the module. `src/wasm3` is the interpreter, configured in `src/wasm3_port.h`.
- Build with `./build.sh` (Docker), or `make` with the fxSDK. This makes `wasm.mpy`. Warnings in `module.c` are errors.
- `test.py` has the tests. It can only be run on a calculator, so ask the user to try it. Don't say that it works because it compiles.

## Read first

The first build downloads PythonExtra+ to `.pythonextra/<version>/`. There:

- `docs/sh/mpy-en.md`: guide to native modules, with their limits and errors
- `ports/sh/native_api.h`: every screen, keyboard, time and file function. This module doesn't use them yet
- `py/dynruntime.h`: every MicroPython function

The same files are at https://github.com/lucio-2005/PythonExtra-Plus. Only functions in these files exist: there's no C standard library, except for `math.h` and what's in `src/libc.c`.

## Rules

- Mark changes to `src/wasm3` with a comment containing "PythonExtra" and list them in `src/wasm3/README.md`.
- The interpreter's operations must end with a jump to the next one. The build checks this. A usual cause of errors is a local variable whose address is passed to a function that isn't inlined.
- The stack is only 16 kB. Call `check_stack()` before anything that uses a lot of it.
- Don't let a Python exception jump over wasm3's functions. Catch it with `TRY()`, save it in the instance and return a trap, as in `call_import()`.
- wasm3's memory is in the Python heap, in a list starting in the `Instance` object. `owner` has to be set while wasm3 runs.
- Variables that are `static` and not `const` can't have an initial value. Set it in `mpy_init()`.
- `mp_obj_get_int()` is unsigned here. Store it in an `int` before using it.
- The calculator is big-endian and WebAssembly is little-endian.
- Make separate commits with clear names.
- After changing one of the `programs`, rebuild its `.wasm` file with the command in `programs/example.c`.
