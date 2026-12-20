- C++17 client for the [ECAppLog](https://github.com/RangelReale/ecapplog) logging GUI. A background
  thread sends the log entries over TCP, and connects again when the connection is lost.
- Log entries have a time, priority, category and message, and can also have a source, colors and
  extra categories.
- `Client::close()` sends the entries that are still queued first, for at most 5 seconds.
- Builds with CMake 3.14 or later on Windows, macOS and Linux, installed or added to a project with
  `FetchContent` or `add_subdirectory`.
