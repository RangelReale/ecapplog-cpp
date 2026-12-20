# Changelog

All notable changes to this project are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [1.0.0] - 2026-12-20

### Added

- C++17 client for the [ECAppLog](https://github.com/RangelReale/ecapplog) logging GUI. A background
  thread sends the log entries over TCP, and connects again when the connection is lost.
- Log entries have a time, priority, category and message, and can also have a source, colors and
  extra categories.
- `Client::close()` sends the entries that are still queued first, for at most 5 seconds.
- Builds with CMake 3.14 or later on Windows, macOS and Linux, installed or added to a project with
  `FetchContent` or `add_subdirectory`.
