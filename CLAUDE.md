# ecapplog-cpp

C++17 client library for the [ECAppLog](https://github.com/RangelReale/ecapplog) logging GUI.
`README.md` is for people who use the library; keep build details here.

The `personal-rules` plugin supplies the general rules (worktrees, commits, merging by stage,
releases, changelog). This file holds only what is specific to this repository.

## Commands

`<preset>` is `windows` (Visual Studio 2022), `windows-ninja` (from a Visual Studio command prompt;
what CI uses), `macos` or `linux`. The presets need CMake 3.21 and build into `build/<preset>/`.

- `cmake --preset <preset>`: configure, with the tests and the sample on. Downloads sockpp, nlohmann
  json and Catch2.
- `cmake --build --preset <preset>`: build.
- `ctest --preset <preset>`: run the tests. Run them before calling a change done.

## Layout

- `include/ecapplogcpp/`: the public headers, the only ones installed.
- `src/`: the implementation. `Client.cpp` holds the worker thread that connects and sends.
- `src/platform/`: code that only some platforms compile, behind one header.
- `src/external/`: `date.h`, copied from another project. Do not edit it.
- `cmake/sockpp/`: adds sockpp, so that its install rules can be left out.
- `sample/`, `tests/`: a sample program and the Catch2 tests.

## Rules

- Code that only one platform compiles goes in `src/platform/<Thing>_<platform>.cpp`, never in an
  `#ifdef` in a shared file: CI's `platforms` rules can only name whole files.
- The library itself builds with CMake 3.14 and C++17: projects that use it may have nothing newer.
- Write the version in `project()` without quotes: the release check cannot read a quoted one.
- `close()` must return within seconds whatever the server does: programs call it when they exit.
- Tests never use the default port: a real viewer can be listening there.
- There is no Qt here, so there are no `scripts/setup.*`; `ci.yml` passes `cmake --version` instead.
