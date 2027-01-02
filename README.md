<div align="center">

<img src="docs/logo.svg" width="80" alt="">

<h1>Pitstop</h1>

<p><b>One command that tells a coding agent whether its edit is good.</b></p>

<p>
<a href="#install">Install</a> &nbsp;·&nbsp;
<a href="#what-it-does">What it does</a> &nbsp;·&nbsp;
<a href="#commands">Commands</a> &nbsp;·&nbsp;
<a href="#see-the-agent-work">Live map</a> &nbsp;·&nbsp;
<a href="#how-well-it-works">Numbers</a> &nbsp;·&nbsp;
<a href="README.ar.md">العربية</a>
</p>

<p>
<img src="https://img.shields.io/badge/C%2B%2B-CMake%20%C2%B7%20Visual%20Studio-3b82f6?style=flat-square&labelColor=1b2130" alt="C++ with CMake or Visual Studio">
<img src="https://img.shields.io/badge/C%23-.NET%208%20and%20newer-8b5cf6?style=flat-square&labelColor=1b2130" alt="C# with .NET 8 and newer">
<img src="https://img.shields.io/badge/Python-pytest%20%C2%B7%20unittest-0d9488?style=flat-square&labelColor=1b2130" alt="Python with pytest or unittest">
<img src="https://img.shields.io/badge/JavaScript%20%C2%B7%20TypeScript-Vitest%20%C2%B7%20Jest%20%C2%B7%20Mocha%20%C2%B7%20Node-ca8a04?style=flat-square&labelColor=1b2130" alt="JavaScript and TypeScript with Vitest, Jest, Mocha or Node's own tests">
<img src="https://img.shields.io/badge/Roblox-Luau%20%C2%B7%20Rojo-e11d48?style=flat-square&labelColor=1b2130" alt="Roblox with Luau and Rojo">
<img src="https://img.shields.io/badge/runs%20on-Windows%20%C2%B7%20Linux-64748b?style=flat-square&labelColor=1b2130" alt="Runs on Windows and Linux">
<a href="LICENSE"><img src="https://img.shields.io/badge/license-MIT-d97706?style=flat-square&labelColor=1b2130" alt="MIT license"></a>
</p>

<picture>
  <source media="(prefers-reduced-motion: reduce)" srcset="docs/galaxy.jpg">
  <img src="docs/galaxy.webp" width="100%" alt="The live map of LevelDB as a galaxy. The agent edits a function, a test breaks four calls away, the functions between them line up, and after the repair every test passes.">
</picture>

</div>

<br>

An agent works in a loop: edit, build, test, read the result. In a large project that loop is slow, because every test runs again, and expensive, because the agent reads thousands of lines to find the two that matter.

Pitstop shortens both. It runs only the tests that the edit reached, and says in a few lines what is wrong, what would be right, and how the edit got there.

<br>

<picture>
  <source media="(max-width: 600px) and (prefers-color-scheme: dark)" srcset="docs/speed-small-dark.svg">
  <source media="(max-width: 600px)" srcset="docs/speed-small-light.svg">
  <source media="(prefers-color-scheme: dark)" srcset="docs/speed-dark.svg">
  <img src="docs/speed-light.svg" width="100%" alt="Seconds until the agent knows whether its edit is good. Abseil, nothing changed: 0.1 with Pitstop, 80 without. Abseil, an edit that 28 tests see: 27 and 91. Polly, nothing changed: 0.1 and 61. Polly, an edit that 2 of 5 test projects see: 7 and 63. Polly, an edit in the core that all 5 use: 58 and 87.">
</picture>

## Install

**With your agent.** Paste this into ChatGPT, Claude Code, or any other agent that can run commands on your computer:

```text
Install Pitstop on this computer by following https://github.com/vaullto/pitstop/blob/main/INSTALL.md
and connect it to this project.
```

**By hand.** You need Git, CMake and a C++ compiler. On Windows, [Visual Studio or its Build Tools](https://visualstudio.microsoft.com/downloads/) with "Desktop development with C++" brings the last two.

```sh
git clone https://github.com/vaullto/pitstop
cd pitstop
./install.sh           # on Windows: .\install.cmd
```

Then, in your project:

```
pitstop init
```

From then on the agent runs `pitstop` after each edit. [INSTALL.md](INSTALL.md) says what each step does, what to do when one fails, and how to remove all of it again.

## What it does

<table>
<tr>
<td width="50%" valign="top">

### Runs less

It knows what each test depends on: the finished program in C++ and C#, the functions it ran in Python, the code it can reach in JavaScript. A comment, or a function the test never calls, changes none of that, so the test is skipped.

An edit starts the build in the background while the agent still thinks. One long Google Test program runs in several parts at once.

</td>
<td width="50%" valign="top">

### Says more

Under each error stands what would be right: the real declaration, the nearest member of the class, the header that is missing.

Python, JavaScript and Luau have no compiler that finds mistakes. Pitstop finds them itself: a name that does not exist, a wrong import, a function that the other file does not have.

Under each broken test stands the edit that broke it, and the calls between the two. What was broken before is marked, and a test that fails only once is called unstable.

</td>
</tr>
<tr>
<td valign="top">

### Knows the code

`pitstop show` prints a function with all that depends on it, near and far. Given a message from the screen, it finds the code that wrote it.

`pitstop rename` changes a name everywhere, checks, and puts everything back if that fails.

</td>
<td valign="top">

### Holds the agent

An agent that changed code and wants to finish is sent back once if the code does not build or a test it broke still fails.

That works in Claude Code, Codex, Gemini CLI and Cursor.

</td>
</tr>
<tr>
<td valign="top">

### Checks what you send out

`pitstop release` builds the version for your customers, runs every test on it and looks at the files: a missing library, a debug runtime, a forgotten key.

</td>
<td valign="top">

### Shows you the work

A live map of the code opens beside the chat in the ChatGPT and Claude apps. It flies to every edit, and shows the way from a change to the test it broke.

</td>
</tr>
</table>

It is one file. Once it is built, it needs nothing beyond the tools of your project, and it changes nothing in your code. What it builds goes to a folder of its own, `.pitstop`, which ignores itself in Git.

### What the agent reads

All is well:

```
$ pitstop
pitstop: ok, 1 test passed, 4 unchanged (build 0.3s, tests 0.0s)
```

A mistake, with the answer under it:

```
$ pitstop
pitstop: BUILD FAILED, 1 error (0.8s)
src/desk.cpp:12: error: 'class Cart' has no member named 'totl'
    > return cart.totl();
    Cart has double total() const  (src/cart.h:7)
```

The same without a compiler, here in Python:

```
$ pitstop
pitstop: CHECK FAILED, 1 error (0.0s)
shop/cart.py:14: 'prise' is not defined
    > return rounded(sum(prise(a, c) for _, a, c in self.lines))
    the nearest name here is price  (line 1)
```

A broken test, and how the edit got there:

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

## `/pitstop`

Write it in front of a request, and the agent does the whole task with Pitstop: it looks at what depends on the code, checks every edit, and is not finished before everything passes.

```
/pitstop fix the crash when saving
```

Alone, it tells you how the project is doing. In the ChatGPT app, type `/` and choose Pitstop. In Claude Code it is `/pitstop`, in the Codex terminal `$pitstop`. For the chat in Claude, add the folder [`skills/pitstop`](skills/pitstop/SKILL.md) to your account as a skill.

## Commands

| Command | What it does |
|---|---|
| `pitstop` | Builds or looks for mistakes, then runs the tests the edit reached |
| `pitstop show <names or text>` | Functions with all that depends on them, or the code behind a message |
| `pitstop rename <old> <new>` | Changes a name everywhere, checks, and undoes it if that fails |
| `pitstop release` | Builds the version for customers, tests it, and looks at the files they get |
| `pitstop slow` | What takes the time: the slowest tests, files and headers, and what would help |
| `pitstop map [file]` | A short tour of the project, or the classes and functions in one file |
| `pitstop find <name>` | Only the places where something is defined, declared and used |
| `pitstop check --all` | Builds and runs everything again |
| `pitstop check --asan` | The usual check, looking for memory bugs (C++ with CMake) |
| `pitstop check --full` | Prints every error, not just the first 8 |
| `pitstop init`, `pitstop uninit` | Connects the coding agents of this project, and undoes that |
| `pitstop plugin` | Adds `/pitstop` and the live map to the ChatGPT and Claude apps on this computer |
| `pitstop galaxy` | Makes the file that opens the map of this project in ChatGPT |

It exits with 0 when all is well, 1 when the build fails, 2 when a test fails or a release is not fit to be sent out, and 3 when it cannot start.

## See the agent work

The map is for you, not for the agent. Every function is a star and every file a sun. The files that most others use are in the golden heart, and each arm is one part of the project. Rings are tests. White is what was edited, red what broke. A dashed line is a call that is likely but not certain.

While the agent works, a comet flies to the function it edits. When a test breaks, the functions between the edit and that test rise out of the galaxy and line up, step by step. Tap a star to see who uses it and what it uses.

The installation adds it to the apps. Restart them once, and then:

- **ChatGPT:** install Pitstop under Plugins. Then run `pitstop galaxy` once in each project and open the `.galaxy` file it makes from the chat.
- **Claude:** ask it in a chat to open the galaxy of your project.

It needs the desktop app, because the code stays on your computer. Nothing runs while no map is open. The plugin has been tested against the official MCP client and app bridge, for both apps. Reports from the apps themselves are welcome.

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

## How well it works

**Speed.** The chart above shows [Abseil](https://github.com/abseil/abseil-cpp) (C++, 307,000 lines, 359 tests) and [Polly](https://github.com/App-vNext/Polly) (C#, 107,000 lines, 3,109 tests), without changing them, on a two-core Linux machine. Abseil was linked with `lld` when Pitstop built it, and with the usual linker otherwise. `dotnet test` runs Polly's tests with two versions of .NET, Pitstop with the newest unless you say `--all`. For the newest alone, `dotnet test` takes 40 to 44 seconds.

Python and JavaScript need no build. On the same machine:

| | Every test | Nothing changed |
|---|---|---|
| [Click](https://github.com/pallets/click) (Python, 2,699 tests) | 6.3 s | 0.1 s |
| [Express](https://github.com/expressjs/express) (JavaScript, 1,317 tests) | 4.1 s | 0.1 s |
| [React Hook Form](https://github.com/react-hook-form/react-hook-form) (TypeScript, 2,625 tests) | 35.7 s | 0.3 s |

How much an edit leaves out depends on the project. After a random edit, Axios left out half of its tests. In the three above, most random edits reach the core that nearly every test goes through, and then nearly every test runs.

**Reading.** When a test of Abseil fails, the agent reads 1,600 characters instead of 25,000 (median of 10 bugs).

**Never skipping a test it should run.** We broke Abseil on purpose in 10 places and Polly in 8, one after the other, and compared with a run of every test. Pitstop reported each test that had to fail: 16 in Abseil and 95 in Polly. In the other languages a program picked the places at random: 35 in Python (Click, Rich) and 70 in JavaScript and TypeScript (Express, Axios, React Hook Form). Pitstop and the run of every test agreed each time.

**Knowing who calls what.** `show` and the map read the text of the code, without a compiler, so a project of 15,000 functions takes less than half a second. To see what that costs in truth, we compared every call with what a real compiler says:

| | Real calls it knows | Of what it claims, right |
|---|---|---|
| LevelDB (C++) | 99.4% | 99.4% |
| Dear ImGui (C++) | 98.4% | 98.3% |
| Fuse (C#, 8,758 functions) | 97.9% | 99.7% |
| Polly (C#, a library of overloads) | 87.6%, and 4.3% as "perhaps" | 94.8% |
| React Hook Form (TypeScript) | 99.9% | 99.8% |
| Express (JavaScript) | 99.9% | 99.8% |

For JavaScript, TypeScript was the judge, and only of what it can follow itself. In seven projects Pitstop knows 98.8% to 99.9% of those calls, and 92.7% to 100% of its claims are confirmed. In Roblox code the judge was luau-lsp: Pitstop knows 94.9% to 100% of the calls in four libraries.

Python seldom says what type a value has, so there we recorded every call while the tests ran. Pitstop knew 91% of them in Rich, 88% in Requests, 83% in Click, and 47% in Flask, where the framework makes most of the calls. Which tests run does not depend on that, but on what each test ran the last time.

**Finding mistakes without a compiler.** In 16 well-known projects, 4,354 files together, Pitstop reports 15 mistakes. Seven are real, such as two calls in [NevermoreEngine](https://github.com/Quenty/NevermoreEngine) of functions that do not exist. The other eight are in templates that hold `{{name}}` in place of a name.

`tests/selftest.cmake` repeats 181 cases on small projects: a broken shared library, a changed data file, a test that hangs, a program started by a test, an agent that stops too early, and so on.

<details>
<summary><b>Abseil on a Windows laptop</b></summary>

<br>

Ryzen 5 240, 6 cores, Visual C++ 14.52, Pitstop 0.3. One of Abseil's tests fails with this compiler on its own.

| | Time |
|---|---|
| First build and all 359 tests | 6 min 7 s |
| Nothing changed | 1.2 s |
| After an edit that one test sees | 17 s |
| After an edit that breaks three tests | 19 s |
| After a typo | 2 s |
| For comparison, every test with plain CTest, without building | 111 s |

</details>

## What it works with

| | Builds with | Tests |
|---|---|---|
| C++ with CMake | Ninja, or Visual Studio's own generator when a project insists on it | everything CTest knows |
| C# and other .NET, SDK projects | `dotnet build`, into `.pitstop`, so a running copy of your program is never in the way | xUnit, NUnit, MSTest and TUnit projects |
| Python 3.8 and newer | nothing to build | pytest and unittest, one test at a time |
| JavaScript and TypeScript, also JSX, Vue and Svelte | nothing to build; the project's own TypeScript checks the types | Vitest, Jest, Mocha and `node --test`, one file at a time. Any other `npm test` runs as a whole |
| Roblox, with the scripts in files | nothing to build | a command that you name in `.pitstop.conf` |
| Visual Studio solutions in C++, old .NET projects, anything else | the command you name in `.pitstop.conf` | the programs and test libraries you name there |

**On Windows**, Visual Studio or its Build Tools with "Desktop development with C++" is enough for C++, and the .NET SDK for C#. Pitstop finds the compiler, CMake and Ninja by itself, so no special command prompt is needed.

**For C#**, tests run with the newest .NET that a project is built for; `--all` adds the others. Code analyzers run only when they could stop the build. `analyzers = off` leaves even those to `pitstop release`, which can save most of the time.

**For Python**, tests run with the virtual environment in the project folder, or else with the Python on the PATH.

**For JavaScript**, run `npm install` first, as the tests need it anyway. In an Electron program, `show` and the map follow `ipcRenderer.invoke` to the `ipcMain.handle` that answers it.

**For Roblox**, the scripts must be files on the computer, as with [Rojo](https://rojo.space). Pitstop does not see scripts that exist only inside Roblox Studio. It follows `require` through the Rojo project, and a `RemoteEvent` from `FireServer` to `OnServerEvent`.

**On Linux**, when `mold` or `lld` is installed, Pitstop links with it. One test program of Abseil takes 11 seconds to link without `lld` and 0.1 seconds with it. `ccache` is used when it is there.

## Settings

None are needed for a CMake project that uses CTest, for C#, Python, JavaScript or Roblox.

<details>
<summary><b>All settings, and projects with a build command of their own</b></summary>

<br>

To change something, put a `.pitstop.conf` in the project folder:

```
cmake = -DMY_OPTION=ON        # passed to CMake; repeat for more
dotnet = -p:MyOption=true     # passed to dotnet build; repeat for more
solution = src/App.slnx       # which one to build, when there are several
data = tests/data             # the files that tests read, also outside the project (../shared); `none` if they read none
always = network_*            # tests that run every time
optimize = 2                  # C++: when the tests themselves are slow (default 0: fastest to build)
analyzers = off               # C#: leave code analyzers to `pitstop release`
python = C:/Python312/python.exe      # which Python runs the tests
pytest = -p no:django         # passed to pytest
types = off                   # TypeScript: do not check the types
test = lune run tests         # runs this instead of the tests that Pitstop finds; repeat for more
known = myGlobal otherGlobal  # names that exist when the program runs, though no file defines them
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

</details>

<details>
<summary><b>What the hooks do</b></summary>

<br>

They only run `pitstop hook`, which does four things.

- After an edit it notes that this agent changed code, starts the build in the background, and tells the agent once for each function who depends on it, if anybody does.
- When you write a request that names a function, a file or a quoted text, it adds where that is in the code. (Claude Code, Codex)
- When the agent wants to finish, and it changed code that has not passed yet, it runs `pitstop`. If that fails, the agent gets the result and continues. This happens once per turn, so an agent that is stuck can still stop and tell you.
- In Claude Code and Gemini CLI, a plain `cmake --build ... && ctest ...` or `dotnet test` becomes `pitstop`. A build alone, a release build, and anything with more to it run as they were written.

An agent that only answered a question, or a test that failed before the edits, never triggers it. Settings files with comments in them are left alone. Codex asks you to trust the hooks once, under `/hooks`.

</details>

## Limits

- It runs tests; it does not write them. Without tests it only tells you that the code compiles, or in Python, JavaScript and Luau that it sees no mistake.
- Code in Python, JavaScript and Luau can do things that nobody can read from it: names made up while it runs, plugins, `eval`. Pitstop reports a mistake only when it is sure, so it does not find them all. Mistakes that were there before the edit are counted, not blamed on it.
- `show` and `rename` read the text of the code, they do not compile it. `rename` refuses when the new name is in use or when two things share the old one, and the build and the tests are its proof. It does not change strings and comments, but says where the name is still mentioned. If a class of a library calls your function by its name, mark it `override`, so that the compiler notices a rename.
- By default, a change to any file that is not code runs every test, since a test might read it. That covers the project and the folders beside it that its code comes from. Set `data` to narrow it, or to name data kept anywhere else.
- A test that depends on the network, a running server or game, the clock or an environment variable can change its result while the program stays the same. List such tests under `always`.
- Editing a function that every test uses runs every test. C# tests are skipped or run by project and JavaScript tests by file, not one by one.
- In a project that CMake, .NET or a command of its own builds, scripts are searched for mistakes too, but their tests do not run. Run `pitstop` in the folder with their `package.json` or `pyproject.toml` for that.
- A C# library made for several versions of .NET is built for all of them in every check, because an edit can break just one. That is why the edit in Polly's core above takes so long.
- `pitstop release` finds what shows in the files. It cannot know whether a protected program still does everything right; the tests and `starts` are there for that.

## Work on Pitstop itself

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

What changed in each version is in [CHANGELOG.md](CHANGELOG.md).

[MIT](LICENSE) licensed. Holding an agent that stops too early is an idea from [Fuse](https://github.com/Litenova-Solutions/Fuse), a tool for C# and web code.
