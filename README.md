# Pitstop

**One command that tells a coding agent whether its C++ or C# edit is good.**

[العربية](README.ar.md)

An agent works in a loop: edit, build, test, read the result. In a large project that loop is slow, because every test runs again, and expensive, because the agent reads thousands of lines to find the two that matter. Pitstop shortens both.

```
$ pitstop
pitstop: ok, 1 test passed, 4 unchanged (build 0.3s, tests 0.0s)
```

```
$ pitstop
pitstop: BUILD FAILED, 1 error (0.8s)
src/desk.cpp:12: error: 'class Cart' has no member named 'totl'
    > return cart.totl();
    Cart has double total() const  (src/cart.h:7)
full log: .pitstop/last.log
```

```
$ pitstop
pitstop: 1 test FAILED, 41 passed, 6 unchanged (build 2.1s, tests 0.4s)

CartTests.Discount: failed
  Expected: 90
  Actual:   95
    at tests/CartTests.cs:31  CartTests.Discount
  from the edit to this test: Tax.Factor -> Cart.Sum -> Cart.Total -> CartTests.Discount

changed since this test last passed:
  src/Tax.cs:8  in public static double Factor
    - public static double Factor => 1.0;
    + public static double Factor => 1.05;
```

**It runs less**

- **Only the tests your edit reached.** It compares each finished test program with the one that last passed. A comment, or a function the test never calls, leaves the program the same, so the test is skipped.
- **Building starts while the agent still thinks.** An edit starts the build in the background. By the time the agent asks, much of it is done. A newer edit stops a build that is out of date.
- **All cores for one long test.** A Google Test program that holds up all the others runs in several parts at once.

**It says more, in fewer lines**

- **Each error once, with the line of code and what would be right:** the declaration behind a call with wrong arguments, the nearest member of the class, the header or namespace that is missing.
- **Which edit broke the test, and how it got there:** the lines changed since the test last passed, and the functions between them and the test.
- **What was broken before.** A test that failed before the edits is marked, so the agent does not chase it. A test that fails once and passes right after is called unstable.

**It knows the code**

- **`pitstop show <name>`** prints a function with everything that depends on it, near and far, and the tests that reach it, so the agent knows what an edit can break before it makes one. It also takes text from the screen or a log: `pitstop show "Could not save a.txt: error 5"` leads to the function that puts this message together.
- **`pitstop rename <old> <new>`** changes a name in every file, builds, tests, and puts everything back if that fails. In C# it follows the name into XAML windows, but not into the words that people read there.

**It does not let the agent stop early.** In Claude Code, Codex, Gemini CLI and Cursor, an agent that changed code and wants to finish is sent back once if the code does not build or a test it broke still fails.

**It looks at what you send out.** `pitstop release` builds the version for your customers, runs every test on it, and [looks at the files](#before-you-send-it-out): a missing library, a debug runtime, a forgotten key.

**It shows you the work.** [A live map](#see-the-agent-work) of the code opens beside the chat in the ChatGPT and Claude apps and flies to every edit.

It is one file, needs nothing beyond the compiler you already have, and changes nothing in your code. What it builds goes to a folder of its own, `.pitstop`, which ignores itself in Git.

## Start

[Build it](#build-it-yourself), which takes less than a minute, put it on your PATH, and in your project run:

```
pitstop init
```

That writes the instructions for coding agents to `AGENTS.md`, includes them from `CLAUDE.md`, and adds the hooks to the settings of the agents it finds in the project (to Claude Code's when it finds none). From then on the agent runs `pitstop` after each edit. `pitstop uninit` takes all of it out again.

**`/pitstop`** asks for more. Write it in front of a request, as in `/pitstop fix the crash when saving`, and the agent does the whole task with Pitstop: it looks at what depends on the code, checks every edit, and is not finished before everything passes. Alone, it tells you how the project is doing. To get it in every project, run this once on a computer:

```
pitstop plugin
```

In the ChatGPT app, type `/` and choose Pitstop. In Claude Code it is `/pitstop`, in the Codex terminal `$pitstop`. For the chat in Claude, add the folder [`skills/pitstop`](skills/pitstop/SKILL.md) to your account as a skill.

| Command | What it does |
|---|---|
| `pitstop` | Builds, then runs the tests the edit reached |
| `pitstop check --asan` | The same, looking for memory bugs (C++ with CMake) |
| `pitstop check --all` | Builds and runs everything again |
| `pitstop check --full` | Prints every error, not just the first 8 |
| `pitstop release` | Builds the version for customers, tests it, and looks at the files they get |
| `pitstop show <names or text>` | Functions with all that depends on them, or the code that contains a text |
| `pitstop rename <old> <new>` | Changes a name everywhere, checks, and undoes it if that fails |
| `pitstop find <name>` | Only the places where something is defined, declared and used |
| `pitstop map` | A short tour of the project: where the code is, what it builds, which files are big |
| `pitstop map <file>` | The classes and functions in a file, with line numbers |
| `pitstop slow` | What takes the time: the slowest tests, files and headers, and what would help |
| `pitstop init` | Connects the coding agents of this project |
| `pitstop uninit` | Undoes that |
| `pitstop plugin` | Adds `/pitstop` and the live map to the ChatGPT and Claude apps on this computer |
| `pitstop galaxy` | Makes the file that opens the map of this project in ChatGPT |

It exits with 0 when all is well, 1 when the build fails, 2 when a test fails or a release is not fit to be sent out, and 3 when it cannot start.

## What it works with

| | Builds with | Tests |
|---|---|---|
| C++ with CMake | Ninja, or Visual Studio's own generator when a project insists on it | everything CTest knows |
| C# and other .NET, SDK projects | `dotnet build`, into `.pitstop`, so a running copy of your program is never in the way | xUnit, NUnit, MSTest and TUnit projects |
| Visual Studio solutions in C++, old .NET projects, anything else | the command you name in `.pitstop.conf` | the programs and test libraries you name there |

**On Windows**, Visual Studio or its Build Tools with "Desktop development with C++" is enough for C++, and the .NET SDK for C#. Pitstop finds the compiler, CMake and Ninja by itself, so no special command prompt is needed.

**For C#**, tests run with the newest .NET that a project is built for; `--all` adds the others. Code analyzers run only when they could stop the build. `analyzers = off` leaves even those to `pitstop release`, which can save most of the time.

**On Linux**, when `mold` or `lld` is installed, Pitstop links with it. One test program of Abseil takes 11 seconds to link without `lld` and 0.1 seconds with it. `ccache` is used when it is there.

## Before you send it out

```
$ pitstop release
pitstop: NOT ready to send out, 2 problems (build 41.0s, tests 3.2s)
  PROBLEM: App.exe needs core.dll, which is not beside it
  PROBLEM: App.exe holds an OpenAI key (sk-proj-abcd...). Anybody who has the file can read it
  note: App.exe shows a folder of this computer to everybody: C:\Users\me\app\App.pdb. ...
  note: App.exe is not signed, so Windows warns whoever opens it
```

All tests run on that version, because the optimizer changes what code with a hidden mistake does. In the files it looks for the debug runtime, missing libraries, a mix of 32 and 64 bit, keys and tokens, folders of your computer, debug files beside the program, and a missing signature.

If your customers get something other than the plain Release build, for example a protected program or an installer folder, say so in `.pitstop.conf`:

```
release = build-for-customers.bat      # builds what you send out
ships = dist/*.exe                     # the files that customers get; repeat for more
ships = dist/*.dll
starts = dist/App.exe                  # opened for 5 seconds to see that it does not crash
```

## See the agent work

![LevelDB as a galaxy: every function is a star, every file a sun, each arm one part of the project](docs/galaxy.jpg)

The map is for you, not for the agent. Every function is a star and every file a sun. The files that most others use are in the golden heart, and each arm is one part of the project. Rings are tests. White is what was edited, red what broke.

While the agent works, a comet flies to the function it edits. When a test breaks, the functions between the edit and that test rise out of the galaxy and line up, step by step. Tap a star to see who uses it and what it uses. A dashed line is a call that is likely but not certain.

```
pitstop plugin      # once on this computer, then restart the app
```

- **ChatGPT:** install Pitstop under Plugins. Then run `pitstop galaxy` once in each project and open the `.galaxy` file it makes from the chat.
- **Claude:** ask it in a chat to open the galaxy of your project.

It needs the desktop app, because the code stays on your computer. Nothing runs while no map is open. The plugin has been tested against the official MCP client and app bridge, for both apps. Reports from the apps themselves are welcome.

## How well it works

**Speed.** On [Abseil](https://github.com/abseil/abseil-cpp) (C++, 307,000 lines, 359 tests) and [Polly](https://github.com/App-vNext/Polly) (C#, 107,000 lines, 3,109 tests), without changing them, on a two-core Linux machine:

| | Plain build and tests | With Pitstop |
|---|---|---|
| Abseil, nothing changed | 80 s | 0.1 s |
| Abseil, an edit that 28 tests see | 91 s | 27 s |
| Polly, nothing changed | 61 s | 0.1 s |
| Polly, an edit that 2 of its 5 test projects see | 63 s | 7 s |
| Polly, an edit in its core, which all 5 use | 87 s | 58 s |
| What the agent reads when a test fails (Abseil, median of 10 bugs) | 25,000 characters | 1,600 characters |

Abseil was linked with `lld` when Pitstop built it, and with the usual linker otherwise. `dotnet test` runs Polly's tests with two versions of .NET, Pitstop with the newest unless you say `--all`. For the newest alone, `dotnet test` takes 40 to 44 seconds.

Abseil on a Windows laptop (Ryzen 5 240, 6 cores, Visual C++ 14.52, Pitstop 0.3), where one of its tests fails with this compiler on its own:

| | Time |
|---|---|
| First build and all 359 tests | 6 min 7 s |
| Nothing changed | 1.2 s |
| After an edit that one test sees | 17 s |
| After an edit that breaks three tests | 19 s |
| After a typo | 2 s |
| For comparison, every test with plain CTest, without building | 111 s |

**Never skipping a test it should run.** We broke Abseil on purpose in 10 places and Polly in 8, one after the other, and compared with a run of every test. Pitstop reported each test that had to fail: 16 in Abseil and 95 in Polly.

**Knowing who calls what.** `show` and the map read the text of the code, without a compiler, so a project of 15,000 functions takes less than half a second. To see what that costs in truth, we compared every call with what a real compiler says:

| | Real calls it knows | Of what it claims, right |
|---|---|---|
| LevelDB (C++) | 99.4% | 99.4% |
| Dear ImGui (C++) | 98.4% | 98.3% |
| Fuse (C#, 8,758 functions) | 97.9% | 99.7% |
| Polly (C#, a library of overloads) | 87.6%, and 4.3% as "perhaps" | 94.8% |

`tests/selftest.cmake` repeats 148 cases on small projects: a broken shared library, a changed data file, a test that hangs, a program started by a test, an agent that stops too early, and so on.

## Settings

None are needed for a CMake project that uses CTest, or for a C# project. To change something, put a `.pitstop.conf` in the project folder:

```
cmake = -DMY_OPTION=ON        # passed to CMake; repeat for more
dotnet = -p:MyOption=true     # passed to dotnet build; repeat for more
solution = src/App.slnx       # which one to build, when there are several
data = tests/data             # the files that tests read, also outside the project (../shared); `none` if they read none
always = network_*            # tests that run every time
optimize = 2                  # C++: when the tests themselves are slow (default 0: fastest to build)
analyzers = off               # C#: leave code analyzers to `pitstop release`
timeout = 120                 # seconds before a stuck test counts as failed
jobs = 4                      # how many things to do at once (default: one per processor thread)
ahead = off                   # do not build in the background after an edit
parts = off                   # do not run a long test program in parts
retry = off                   # do not run a failed test a second time
```

For Visual Studio solutions with C++ and other build systems, `pitstop init` writes a `.pitstop.conf` with the build command and the names of the test programs:

```
build = msbuild App.sln /m /v:m /nologo /p:Configuration=Debug /p:Platform=x64
tests = *Debug/*Test*.exe
ahead = on                    # build in the background after an edit, if this command may run at any time
```

That command builds where it always does, so a solution's Debug output goes to its usual Debug folder. Pitstop skips it when no file has changed.

## What the hooks do

They only run `pitstop hook`, which does four things.

- After an edit it notes that this agent changed code, starts the build in the background, and tells the agent once for each function who depends on it, if anybody does.
- When you write a request that names a function, a file or a quoted text, it adds where that is in the code. (Claude Code, Codex)
- When the agent wants to finish, and it changed code that has not passed yet, it runs `pitstop`. If that fails, the agent gets the result and continues. This happens once per turn, so an agent that is stuck can still stop and tell you.
- In Claude Code and Gemini CLI, a plain `cmake --build ... && ctest ...` or `dotnet test` becomes `pitstop`. A build alone, a release build, and anything with more to it run as they were written.

An agent that only answered a question, or a test that failed before the edits, never triggers it. Settings files with comments in them are left alone.

## Limits

- `show` and `rename` read the text of the code, they do not compile it. `rename` refuses when the new name is in use or when two things share the old one, and the build and the tests are its proof. It does not change strings and comments, but says where the name is still mentioned. If a class of a library calls your function by its name, mark it `override`, so that the compiler notices a rename.
- It runs tests; it does not write them. Without tests it only tells you that the code compiles.
- By default, a change to any file that is not code runs every test, since a test might read it. That covers the project and the folders beside it that its code comes from. Set `data` to narrow it, or to name data kept anywhere else.
- A test that depends on the network, a running server or game, the clock or an environment variable can change its result while the program stays the same. List such tests under `always`.
- Editing a function that every test uses runs every test. C# tests are skipped or run by project, not one by one.
- A C# library made for several versions of .NET is built for all of them in every check, because an edit can break just one. That is why the edit in Polly's core above takes so long.
- `pitstop release` finds what shows in the files. It cannot know whether a protected program still does everything right; the tests and `starts` are there for that.
- The first build is a full one, in a separate folder.

## Build it yourself

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

MIT licensed. Holding an agent that stops too early is an idea from [Fuse](https://github.com/Litenova-Solutions/Fuse), a tool for C# and web code.
