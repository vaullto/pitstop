# Install Pitstop

Written for a coding agent that installs Pitstop for somebody. The steps work as well by hand.

## Before you begin

- **Git**, **CMake 3.20 or newer** and **a C++20 compiler**. On Windows, Visual Studio 2022 or newer, or its Build Tools, brings the last two with the workload "Desktop development with C++". The script finds them there, even when `cmake` is not on the PATH. If they are missing, tell the person first: they take several gigabytes.
- **For C# projects**, the .NET SDK 8 or newer. **For Python**, version 3.8 or newer, with the packages that the tests need. **For JavaScript and TypeScript**, Node 20 or newer, and the packages of the project installed with `npm install`. **For Roblox**, the scripts as files on the computer, as with Rojo.
- The steps use the network and write outside the project: into the home folder and, on Windows, to the PATH of this user. If you work in a sandbox, ask for that permission now.

## 1. Build it

Updates are built from the source, so keep it where it can stay.

Windows, in PowerShell:

```powershell
git clone https://github.com/vaullto/pitstop "$env:LOCALAPPDATA\Pitstop\source"
& "$env:LOCALAPPDATA\Pitstop\source\install.cmd"
```

Linux:

```sh
git clone https://github.com/vaullto/pitstop ~/.local/share/pitstop
~/.local/share/pitstop/install.sh
```

The script builds Pitstop in about a minute, puts it on the PATH and runs `pitstop plugin`. That gives `/pitstop` to Codex and Claude Code, and the live map to the ChatGPT and Claude apps.

**Check:** near the end it prints the version, such as `pitstop 0.6.0`. Terminals and apps that are open already do not know the new PATH. Until they are restarted, use the full path: `%LOCALAPPDATA%\Pitstop\bin\pitstop.exe`, or `~/.local/bin/pitstop`. If a new terminal still shows an older version, `where.exe pitstop` or `which -a pitstop` finds the old copy. Delete that one.

## 2. Connect a project

In the folder of the project:

```
pitstop init
pitstop
```

`init` writes short instructions to `AGENTS.md` and adds hooks for the agents it finds there. The first `pitstop` builds everything and runs every test once, so it takes as long as that does. Later ones are short.

**Check:** the last line begins with `pitstop: ok`. Otherwise:

| It says | Do this |
|---|---|
| `wrote .pitstop.conf` | The project is not built with CMake or the .NET SDK, and has no Python, JavaScript or Luau. Open `.pitstop.conf` and put in the command that builds it and where its test programs are |
| `BUILD FAILED` or `CONFIGURE FAILED` | Read the errors. If the project needs options, put them into `.pitstop.conf`, such as `cmake = -DMY_OPTION=ON` |
| it built the wrong solution | Name the right one in `.pitstop.conf`: `solution = src/App.slnx` |
| tests `failed before your edits too` | They were broken before. Pitstop works; tell the person which tests those are |
| `CHECK FAILED` | It found mistakes in Python, JavaScript or Luau code. Read them. A name that does exist when the program runs goes into `.pitstop.conf`, as in `known = myGlobal` |
| `no test ran` | It says why, such as packages that are not installed, or the wrong Python. Another one is named in `.pitstop.conf`, as in `python = C:/Python312/python.exe` |
| `this project has no tests` | Pitstop can only see whether the code compiles, or has mistakes that show without running it. Offer to write a first test |

## 3. Tell the person

- **Restart the ChatGPT and Claude apps once.** They read the PATH and the skills when they start.
- **Codex runs hooks only after you trust them.** Type `/hooks` in the project and trust those that say `pitstop hook`. Without them Pitstop still works, but the agent is not held when it stops too early.
- **`/pitstop`:** in ChatGPT, type `/` and choose Pitstop. In Claude Code, type `/pitstop`. Then write what you want, as in `/pitstop fix the crash when saving`.
- **The live map:** in ChatGPT, open Plugins and install Pitstop, run `pitstop galaxy` in the project, and open the `.galaxy` file it makes. In the Claude app, ask for the galaxy of the project.

## Only `/pitstop` is missing

Run `pitstop plugin`. Without the program, copy the folder [`skills/pitstop`](skills/pitstop) to `~/.agents/skills/pitstop` for ChatGPT and Codex, and to `~/.claude/skills/pitstop` for Claude Code. In the chat of Claude, add it to the account as a skill.

## Update

Run `git pull` in the source folder and then the script again. After that, `pitstop init` in each project brings its hooks up to date.

## Remove

Run `pitstop uninit` in each project. Then delete these:

- `%LOCALAPPDATA%\Pitstop`, or `~/.local/share/pitstop`, `~/.local/bin/pitstop` and `~/.cache/pitstop`
- `~/.codex/plugins/pitstop`, `~/.agents/skills/pitstop` and `~/.claude/skills/pitstop`
- the entry `pitstop` in `~/.agents/plugins/marketplace.json` and in `claude_desktop_config.json` of the Claude app
