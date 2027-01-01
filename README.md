# Pitstop

**One command that tells a coding agent whether its C++ edit is good.**

[العربية](README.ar.md)

An agent works in a loop: edit, build, test, read the result. In a large C++ project that loop is slow, because every test runs again, and expensive, because the agent reads thousands of lines to find the two that matter. Pitstop shortens both.

```
$ pitstop
pitstop: ok, 1 test passed, 4 unchanged (build 0.3s, tests 0.0s)
```

```
$ pitstop
pitstop: BUILD FAILED, 1 error (0.8s)
src/price.cpp:3: error: no match for 'operator-' (operand types are 'Money' and 'double')
    > return total - discount * 0.5;
full log: .pitstop/last.log
```

- **Runs only the tests your edit reached.** It compares each finished test program with the one that last passed. A comment, or a function the test never calls, leaves the program the same, so the test is skipped.
- **Prints only what matters.** Each error once, with the line of code. An error deep in a library header is traced back to your own line.
- **Needs no changes to your code.** A CMake project is built in a folder of its own, `.pitstop`, which ignores itself in Git.
- **Does not let the agent stop early.** In Claude Code, Codex, Gemini CLI and Cursor, an agent that changed C++ code and wants to finish is sent back once if the code does not build or a test it broke still fails.
- **Knows what was already broken.** A test that failed before the edits is marked, so the agent does not chase it or take the blame for it.
- **Finds the code at once.** `pitstop show <name>` prints a function together with its callers and the functions it uses. It also takes text from the screen or a log: `pitstop show "Could not save"` leads to the function that says it.
- **Edits everywhere in one step.** `pitstop rename <old> <new>` changes a name in every file, builds, tests, and puts everything back if that fails.
- **Names the edit that broke it.** When a test starts to fail, the lines changed since it last passed are listed below the failure.
- **Finds memory bugs** with `pitstop check --asan`.
- **Shows you the work.** [A live map](#see-the-agent-work) of the code opens beside the chat in the ChatGPT app and flies to every edit.
- **One file, no dependencies** beyond the CMake and compiler you already have.

## Start

[Build it](#build-it-yourself), which takes a few seconds, put it on your PATH, and in your project run:

```
pitstop init
```

That writes the instructions for coding agents to `AGENTS.md`, includes them from `CLAUDE.md`, and adds the hooks to the settings of the agents it finds in the project (to Claude Code's when it finds none). From then on the agent runs `pitstop` after each edit. `pitstop uninit` takes all of it out again.

| Command | What it does |
|---|---|
| `pitstop` | Builds, then runs the tests the edit reached |
| `pitstop check --asan` | The same, looking for memory bugs |
| `pitstop check --all` | Runs every test again |
| `pitstop check --full` | Prints every error, not just the first 8 |
| `pitstop map` | A short tour of the project: where the code is, what it builds, which files are big |
| `pitstop map <file>` | The classes and functions in a file, with line numbers |
| `pitstop show <name or text>` | A function with its callers and what it uses, or the code that contains a text |
| `pitstop rename <old> <new>` | Changes a name everywhere, checks, and undoes it if that fails |
| `pitstop find <name>` | Only the places where something is defined, declared and used |
| `pitstop init` | Connects the coding agents of this project |
| `pitstop uninit` | Undoes that |
| `pitstop plugin` | Adds the live map to the ChatGPT app on this computer |
| `pitstop galaxy` | Makes the file that opens the map of this project there |

It exits with 0 when all is well, 1 when the build fails, 2 when a test fails, and 3 when it cannot start.

## See the agent work

![LevelDB as a galaxy: every function is a star, every file a sun, each arm one part of the project](docs/galaxy.jpg)

The map is for you, not for the agent. Every function is a star and every file a sun. The files that most others use are in the golden heart, and each arm is one part of the project. Rings are tests.

While the agent works, a comet flies to the function it edits. When a test breaks, the functions between the edit and that test rise out of the galaxy and line up, step by step. Tap a star to see who uses it and what it uses.

```
pitstop plugin      # once on this computer: then restart the ChatGPT app and install Pitstop under Plugins
pitstop galaxy      # once in each project: then open the .galaxy file it makes from the chat
```

The map needs the desktop app, because the code stays on your computer. It reads the code as text, like the rest of Pitstop, and draws a call only when it can tell which function is meant, so some calls are missing. Nothing runs while no map is open.

The plugin has been tested against the official MCP client and app bridge. Reports from the ChatGPT app itself are welcome.

## How well it works

Measured on [Abseil](https://github.com/abseil/abseil-cpp) (307,000 lines, 359 tests) without changing it, on a two-core Linux machine.

| | Without Pitstop | With Pitstop |
|---|---|---|
| Nothing changed | 80 s | 0.1 s |
| What the agent reads when a test fails (median of 10 bugs) | 25,000 characters | 1,600 characters |

The same project on a Windows laptop (Ryzen 5 240, 6 cores, Visual C++ 14.52), where one of its tests fails with this compiler on its own:

| | Time |
|---|---|
| First build and all 359 tests | 6 min 7 s |
| Nothing changed | 1.2 s |
| After an edit that one test sees | 17 s |
| After an edit that breaks three tests | 19 s |
| After a typo | 2 s |
| For comparison, every test with plain CTest, without building | 111 s |

Getting to know `imgui.cpp` from [Dear ImGui](https://github.com/ocornut/imgui) takes 1,006,000 characters as a whole file and 23,000 as `pitstop map imgui.cpp`. Pitstop reads C++ without a compiler, so that list is nearly complete rather than exact: compared with Universal Ctags it has 98.6% of the classes and functions in Dear ImGui and 97.6% of those in Abseil. Most of the rest are small types declared inside functions.

To check that it never skips a test it should run, we broke Abseil on purpose in 10 places. Sixteen tests had to fail, and Pitstop reported all sixteen. Each answer took 6 to 20 seconds, except for two bugs in code that about 150 tests use, which took 130 seconds.

`tests/selftest.cmake` repeats 103 such cases on a small project: a broken shared library, a changed data file, a test that hangs, a program started by a test, an agent that stops too early, and so on.

## Settings

None are needed for a CMake project that uses CTest. To change something, put a `.pitstop.conf` in the project folder:

```
cmake = -DMY_OPTION=ON        # passed to CMake; repeat for more
data = tests/data             # the files that tests read, also outside the project (../shared); `none` if they read none
always = network_*            # tests that run every time
optimize = 2                  # when the tests themselves are slow (default 0: fastest to build)
timeout = 120                 # seconds before a stuck test counts as failed
jobs = 4                      # how many things to do at once (default: one per processor thread)
```

For Visual Studio solutions and other build systems, `pitstop init` writes a `.pitstop.conf` with the build command and the names of the test programs:

```
build = msbuild App.sln /m /v:m /nologo /p:Configuration=Debug /p:Platform=x64
tests = *Debug/*Test*.exe
```

That command builds where it always does, so a solution's Debug output goes to its usual Debug folder. Release builds are not touched.

## What the hooks do

They only run `pitstop hook`, which does three things.

- After an edit to a C++ file it notes that this agent changed code. Nothing is built.
- When the agent wants to finish, and it changed code that has not passed yet, it runs `pitstop`. If that fails, the agent gets the result and continues. This happens once per turn, so an agent that is stuck can still stop and tell you.
- In Claude Code and Gemini CLI, a plain `cmake --build ... && ctest ...` becomes `pitstop`. A build alone, a release build, and anything with more to it run as they were written.

An agent that only answered a question, or a test that failed before the edits, never triggers it. Settings files with comments in them are left alone.

## On Windows

Visual Studio or its Build Tools with "Desktop development with C++" is enough. Pitstop finds the compiler, CMake and Ninja by itself, so no special command prompt is needed. CMake projects are built with Ninja, because MSBuild needed 40 seconds on the project above just to see that nothing had changed. If a project only works with Visual Studio's own generator, Pitstop falls back to it.

## Limits

- `show` and `rename` read the text of the code, they do not compile it. `rename` refuses when the new name is in use or when two things share the old one, and the build and the tests are its proof. It does not change strings and comments, but says where the name is still mentioned. If a class of a library calls your function by its name, mark it `override`, so that the compiler notices a rename.
- It runs tests; it does not write them. Without tests it only tells you that the code compiles.
- By default, a change to any file that is not code runs every test, since a test might read it. That covers the project and the folders beside it that its code comes from. Set `data` to narrow it, or to name data kept anywhere else.
- A test that depends on the network, a running server or game, the clock or an environment variable can change its result while the program stays the same. List such tests under `always`.
- Editing a function that every test uses runs every test.
- The first build is a full one, in a separate folder.

## C# projects

Use [Fuse](https://github.com/Litenova-Solutions/Fuse), which does this and more for C# and web code. Holding an agent that stops too early is an idea we took from it.

## Build it yourself

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

MIT licensed.
