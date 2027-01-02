---
name: pitstop
description: Works on C++, C#, Python, JavaScript, TypeScript and Roblox Lua code with the pitstop command, from finding the code to the last check. Use it when the person types /pitstop or asks to work with Pitstop.
allowed-tools: Bash(pitstop) Bash(pitstop *) PowerShell(pitstop) PowerShell(pitstop *)
---

Do the task with `pitstop` from beginning to end. It answers in a few lines what otherwise takes many files and long logs. If the person named no task, run `pitstop` and tell them in plain words how the project is doing.

1. **Start.** If you are going to change code and `AGENTS.md` does not mention pitstop yet, run `pitstop init` in the project folder.
2. **Find.** `pitstop show <names>` prints functions with all that depends on them and the tests that reach them. It also takes a message from the screen or a log. `pitstop map` and `pitstop map <file>` show what is where. Open whole files only when this is not enough.
3. **Before an edit,** read who depends on the function. All of it must still work afterwards.
4. **After each edit,** run `pitstop`, not the compiler or the tests themselves. When something is wrong, it names the line, what would be right, and the edit that broke a test. Fix that and run it again.
5. **A name** is changed with `pitstop rename <old> <new>` only.
6. **A bug** first gets a test that fails because of it. Never weaken a test to make it pass.
7. **Finish** when the last `pitstop` printed `ok`. Tell the person in plain words what you changed and what was checked. If something still fails, say so.

Before a version of a C++ or C# program goes to customers, run `pitstop release` and fix every PROBLEM it names. When checks are slow, `pitstop slow` says why.

Where the project cannot be built, such as a Windows program in a cloud workspace, `show`, `find` and `map` still work. Say plainly that the check has not run.

If there is no `pitstop` command, install it by following https://github.com/vaullto/pitstop/blob/main/INSTALL.md. That takes about a minute.
