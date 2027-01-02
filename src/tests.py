# Runs the Python tests of a project for Pitstop and writes down which code each of them used. After an edit, Pitstop then
# runs only those that the edit can reach. Started as: python tests.py plan.json answers
import json
import os
import sys
import threading
import time

with open(sys.argv[1], encoding="utf-8") as f:
    plan = json.load(f)
answers = open(sys.argv[2], "w", encoding="utf-8", buffering=1)
root = os.path.realpath(plan["root"])
inside = os.path.join(root, "")
here = os.path.dirname(os.path.abspath(__file__))
sys.path[:] = [p for p in sys.path if os.path.abspath(p or ".") != here]
if root not in sys.path:
    sys.path.insert(0, root)


def say(**what):
    answers.write(json.dumps(what) + "\n")


# ---------------------------------------------------------------- which files are the project's own
numbers = {}        # path as Python knows it -> number, or -1 for a file of somebody else
not_ours = tuple(os.sep + d + os.sep for d in ("site-packages", "dist-packages", ".pitstop", ".git", "node_modules", "__pycache__", ".pytest_cache", ".venv", "venv", ".tox", ".nox", ".eggs"))
libs = tuple(os.path.join(os.path.realpath(p), "") for p in {sys.prefix, sys.base_prefix} if not inside.startswith(os.path.join(os.path.realpath(p), "")))


def number(path):
    n = numbers.get(path)
    if n is None:
        n = -1
        try:
            p = os.path.realpath(path)
            if p.startswith(inside) and not p.startswith(libs) and not any(d in p[len(root):] for d in not_ours):
                r = p[len(inside):].replace(os.sep, "/")
                n = by_name.get(r, -1)
                if n < 0:
                    n = by_name[r] = len(by_name)
                    say(file=n, path=r)
        except (OSError, ValueError, TypeError):
            pass
        numbers[path] = n
    return n


by_name = {}


# ---------------------------------------------------------------- what runs, what is loaded, what is read
class Used:
    __slots__ = ("code", "loads", "reads", "all")

    def __init__(self):
        self.code, self.loads, self.reads, self.all = set(), set(), set(), False

    def add(self, other):
        self.code |= other.code
        self.loads |= other.loads
        self.reads |= other.reads
        self.all = self.all or other.all


now = Used()        # everything that runs is added here
codes = {}


def place(code):
    k = codes.get(code)
    if k is None:
        n = number(code.co_filename) if code.co_filename[:1] != "<" else -1
        k = codes[code] = (n, code.co_firstlineno if code.co_name != "<module>" else 0) if n >= 0 else False
    return k


if hasattr(sys, "monitoring"):
    mon = sys.monitoring
    tool = next(i for i in (3, 4, 2, 0, 1) if mon.get_tool(i) is None)
    mon.use_tool_id(tool, "pitstop")

    repeats, disabled = 0, False

    def started(code, offset):
        global repeats, disabled
        k = codes.get(code)
        if k is None:
            k = place(code)
        if not k:
            return mon.DISABLE
        if k[1]:
            if k not in now.code:
                now.code.add(k)
            else:       # once is enough to know, and a function that runs a million times costs time
                repeats += 1
                if repeats > 500:
                    disabled = True
                    return mon.DISABLE
        else:
            now.loads.add(k[0])

    for e in (mon.events.PY_START, mon.events.PY_RESUME):
        mon.register_callback(tool, e, started)
    mon.set_events(tool, mon.events.PY_START | mon.events.PY_RESUME)

    def again():
        global repeats, disabled
        repeats = 0
        if disabled:
            disabled = False
            mon.restart_events()
else:
    def called(frame, event, arg):
        if event == "call":
            code = frame.f_code
            k = codes.get(code)
            if k is None:
                k = place(code)
            if k:
                if k[1]:
                    now.code.add(k)
                else:
                    now.loads.add(k[0])

    threading.setprofile(called)
    sys.setprofile(called)

    def again():
        if sys.getprofile() is None:        # a test took it away
            sys.setprofile(called)

alone = {"git", "hg", "svn", "uname", "which", "where", "ldd", "ldconfig", "file", "stty", "tput", "locale", "gcc", "cc", "clang", "sysctl", "ver", "lsb_release", "hostname", "id", "whoami", "ps", "df", "ffmpeg", "ffprobe", "less", "more"}


def watch(event, args):
    try:
        if event == "open":
            path, mode = args[0], args[1]
            if isinstance(path, bytes):
                path = os.fsdecode(path)
            if not isinstance(path, str) or path.endswith((".py", ".pyc", ".pyi")) or (isinstance(mode, str) and mode[:1] in "wax"):
                return
            n = number(path)
            if n >= 0:
                now.reads.add(n)
        elif event in ("os.listdir", "os.scandir", "sqlite3.connect"):
            n = number(args[0] if args and args[0] is not None else ".")
            if n >= 0:
                now.reads.add(n)
        elif event == "subprocess.Popen":
            a = args[1]
            first = a if isinstance(a, str) else os.fsdecode(a[0]) if a else ""
            name = os.path.basename(first.split(" ")[0]).lower()
            if name.endswith(".exe"):
                name = name[:-4]
            if name not in alone:
                now.all = True
        elif event in ("os.system", "os.exec", "os.posix_spawn", "os.spawn", "os.fork", "os.forkpty", "pty.spawn"):
            now.all = now.all or event != "os.posix_spawn"
    except Exception:
        pass


sys.addaudithook(watch)


def numbers_of(s):
    return " ".join(map(str, sorted(s)))


def told(name, file, outcome, secs, used, text=""):
    say(t=name, file=file, o=outcome, s=round(secs, 4), f=" ".join("%d:%d" % k for k in sorted(used.code)), m=numbers_of(used.loads), d=numbers_of(used.reads), a=used.all, x=text[:20000])


def explain(kind, value, trace):
    """The exception, and the lines of the project that led to it, the last one first."""
    import linecache
    import traceback
    lines, places, t = [], [], trace
    while t is not None:
        c = t.tb_frame.f_code
        if number(c.co_filename) >= 0 and "__tracebackhide__" not in t.tb_frame.f_locals:
            places.append((os.path.realpath(c.co_filename)[len(inside):].replace(os.sep, "/"), t.tb_lineno, getattr(c, "co_qualname", c.co_name).replace("<locals>.", "")))
        t = t.tb_next
    if places:
        f, n, _ = places[-1]
        code = linecache.getline(os.path.join(root, f), n).strip()
        if code:
            lines.append("> " + code)
    lines += "".join(traceback.format_exception_only(kind, value)).rstrip().split("\n")
    shown = places[::-1]
    if len(shown) > 8:
        shown = shown[:5] + [None] + shown[-2:]
    for p in shown:
        lines.append("at %s:%d  %s" % p if p else "...")
    return lines


skip, only = set(plan.get("skip") or ()), set(plan.get("only") or ())


# ---------------------------------------------------------------- pytest
def with_pytest():
    import pytest

    class Plugin:
        def __init__(self):
            self.fixtures, self.reports, self.texts, self.first, self.failed = {}, [], [], {}, 0

        @pytest.hookimpl(trylast=True)
        def pytest_collection_modifyitems(self, config, items):
            ids = {}
            for i in items:
                ids.setdefault(i.nodeid.split("::")[0], []).append(i.nodeid)
            say(collected=ids)
            keep = [i for i in items if (i.nodeid in only if only else i.nodeid not in skip)]
            gone = [i for i in items if not (i.nodeid in only if only else i.nodeid not in skip)]
            if gone:
                config.hook.pytest_deselected(items=gone)
                items[:] = keep

        def pytest_collectreport(self, report):
            if report.failed:
                text = str(report.longrepr)
                lines = [l[4:] for l in text.split("\n") if l.startswith("E   ")] or text.strip().split("\n")[-12:]
                places = []
                for l in text.split("\n"):
                    a = l.split(":")
                    if len(a) > 1 and a[1].isdigit() and a[0].endswith(".py") and not l.startswith((" ", "E")):
                        places.append("at %s:%s" % (a[0].replace(os.sep, "/"), a[1]))
                say(t=report.nodeid or "pytest", file=report.nodeid.split("::")[0], o="error", s=0, f="", m="", d="", a=True, x="\n".join(lines + places[::-1][:6]))

        @pytest.hookimpl(hookwrapper=True)
        def pytest_fixture_setup(self, fixturedef, request):
            global now
            outer, now = now, Used()
            again()
            yield
            mine, now = now, outer
            now.add(mine)
            again()
            if fixturedef.scope != "function":
                self.fixtures[id(fixturedef)] = mine        # the tests that share it did not run it themselves

        @pytest.hookimpl(hookwrapper=True)
        def pytest_runtest_protocol(self, item, nextitem):
            global now
            outer, now = now, Used()
            self.reports, self.texts = [], []
            say(begin=item.nodeid)
            again()
            yield
            mine, now = now, outer
            info = getattr(item, "_fixtureinfo", None)
            for defs in (info.name2fixturedefs.values() if info else ()):
                for d in defs:
                    if id(d) in self.fixtures:
                        mine.add(self.fixtures[id(d)])
            secs = sum(r.duration for r in self.reports)
            bad = [r for r in self.reports if r.failed]
            outcome = "failed" if bad else "skipped" if any(r.skipped for r in self.reports) else "passed"
            told(item.nodeid, item.nodeid.split("::")[0], outcome, secs, mine, "\n".join(self.texts))

        def pytest_runtest_logreport(self, report):
            self.reports.append(report)

        @pytest.hookimpl(hookwrapper=True)
        def pytest_runtest_makereport(self, item, call):
            many = self.failed >= 30
            if many:
                item.config.option.tbstyle = "no"       # to print where a test failed takes pytest longer than most tests do
            result = yield
            report = result.get_result()
            if not report.failed:
                return
            lines = []
            self.failed += 1
            if call.excinfo is not None:
                e = call.excinfo
                long = e.exconly(tryshort=True).split("\n") if many else [l[4:] for l in str(report.longrepr).split("\n") if l.startswith("E   ")]
                lines = explain(e.type, e.value, e.tb)
                if long:        # what pytest found out about the values says more than the exception
                    at = [l for l in lines if l.startswith(("at ", "..."))]
                    lines = [l for l in lines if l.startswith("> ")] + long[:14] + at
            else:
                lines = str(report.longrepr).strip().split("\n")[-14:]
            if report.when != "call":
                lines.insert(0, "while it was " + ("prepared" if report.when == "setup" else "cleaned up") + ":")
            for name, text in report.sections:
                text = text.strip().split("\n")
                if text != [""]:
                    lines += [name.replace("Captured ", "").replace(" call", "") + ":"] + ["  " + l for l in text[-8:]]
            self.texts.append("\n".join(lines))

    args = ["--rootdir=" + root, "-o", "cache_dir=" + os.path.join(here, "cache"), "--maxfail=0", "-p", "no:randomly"]      # without a rootdir the names of the tests change with the files that are asked for
    for module, arg in (("xdist", "-n0"), ("pytest_cov", "--no-cov")):
        try:
            __import__(module)
            args.append(arg)
        except ImportError:
            pass
    return pytest.main(args + list(plan.get("args") or ()) + list(plan.get("files") or ()), plugins=[Plugin()])


# ---------------------------------------------------------------- unittest
def with_unittest():
    import unittest
    global now

    class Result(unittest.TextTestResult):
        def startTest(self, test):
            global now
            super().startTest(test)
            self.outer, now = now, Used()
            self.text, self.outcome, self.begun = [], "passed", time.perf_counter()
            say(begin=name_of(test))
            again()

        def stopTest(self, test):
            global now
            mine, now = now, self.outer
            now.add(mine) if self.testsRun == 0 else None
            mine.code |= shared.code
            mine.loads |= shared.loads
            mine.reads |= shared.reads
            told(name_of(test), file_of(test), self.outcome, time.perf_counter() - self.begun, mine, "\n".join(self.text))
            super().stopTest(test)

        def wrong(self, test, err):
            if hasattr(self, "text"):
                self.outcome = "failed"
                self.text += explain(*err)
            else:
                told(str(test), "", "error", 0, Used(), "\n".join(explain(*err)))

        def addFailure(self, test, err):
            super().addFailure(test, err)
            self.wrong(test, err)

        def addError(self, test, err):
            super().addError(test, err)
            self.wrong(test, err)

        def addSubTest(self, test, subtest, err):
            super().addSubTest(test, subtest, err)
            if err is not None:
                self.wrong(test, err)

        def addSkip(self, test, reason):
            super().addSkip(test, reason)
            self.outcome = "skipped"

    def file_of(test):
        m = sys.modules.get(type(test).__module__)
        f = getattr(m, "__file__", "") or ""
        f = os.path.realpath(f) if f else ""
        return f[len(inside):].replace(os.sep, "/") if f.startswith(inside) else ""

    def name_of(test):
        f = file_of(test)
        return f + "::" + type(test).__qualname__ + "::" + getattr(test, "_testMethodName", str(test)) if f else test.id()

    loader, suite, ids, shared = unittest.defaultTestLoader, unittest.TestSuite(), {}, Used()

    def tests_in(s):
        for t in s:
            if isinstance(t, unittest.TestSuite):
                yield from tests_in(t)
            else:
                yield t

    for path in plan.get("files") or ():
        d, stem = os.path.split(path)
        parts = [os.path.splitext(stem)[0]]
        while d and os.path.exists(os.path.join(root, d, "__init__.py")):
            d, last = os.path.split(d)
            parts.insert(0, last)
        folder = os.path.join(root, d)
        if folder not in sys.path:
            sys.path.insert(0, folder)
        try:
            __import__(".".join(parts))
            found = list(tests_in(loader.loadTestsFromModule(sys.modules[".".join(parts)])))
        except unittest.SkipTest:
            continue
        except BaseException:
            e = sys.exc_info()
            told(path, path, "error", 0, Used(), "\n".join(explain(*e)))
            continue
        ids[path] = [name_of(t) for t in found]
        suite.addTests(t for t in found if (name_of(t) in only if only else name_of(t) not in skip))
    say(collected=ids)
    shared, now = now, Used()
    shared.loads = set()
    return 0 if unittest.TextTestRunner(resultclass=Result, verbosity=0, buffer=True).run(suite).wasSuccessful() else 1


code = 3
try:
    code = with_pytest() if plan["runner"] == "pytest" else with_unittest()
finally:
    sys.setprofile(None)
    say(loaded=numbers_of(now.loads), early=" ".join("%d:%d" % k for k in sorted(now.code)))      # what ran outside of every test, mostly while files were loaded
    import site
    say(done=int(code), python=sys.version.split()[0], site=[p for p in list(getattr(site, "getsitepackages", lambda: [])()) + [site.getusersitepackages()] if os.path.isdir(p)])
    answers.close()
    sys.stdout.flush()
    sys.stderr.flush()
    os._exit(int(code) if int(code) < 126 else 1)       # threads that a test left behind do not hold it up
