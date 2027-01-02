# Changes

## 0.5.0 (January 2, 2027)

- **C#** and other .NET projects: the map, `show`, `rename` and checks. Only test projects whose code changed run again.
- **What an edit reaches.** `show` lists everything that depends on a function, near and far, and the tests that reach it. Calls are found by type: 99% of the real ones in LevelDB instead of 87%.
- **What would be right** stands under an error: the declaration, the nearest member, the missing header or namespace.
- **Messages from the screen** lead to the code that puts them together, also when values are filled in. Names may be remembered roughly.
- **Less waiting.** An edit starts the build in the background. Long Google Test programs run in parts. `mold`, `lld` and `ccache` are used when they are there.
- **`pitstop release`** builds the version for customers, tests it and looks at the files. **`pitstop slow`** tells what takes the time.
- **`/pitstop`** for ChatGPT, Codex and Claude Code, and the live map inside the Claude app.
- A test that fails once and passes right after is called unstable.

## 0.4.0

- A live map of the code beside the chat in the ChatGPT app.

## 0.3.0 and 0.3.1

- `show`, `rename`, and the edit that broke a test.

## 0.2.3

- The first public version, for C++: only the tests that an edit reached, errors in a few lines, memory checks, and agents that are held when they stop too early.
