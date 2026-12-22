"""Console output for the ngflash tools: short step lines, one progress bar
per long phase, and a final OK/FAIL line. Everything in detail goes to the
log files; --verbose shows that detail on the console as well.

ASCII only. On a terminal the bar is redrawn in place with \\r; when the
output goes to a file or a pipe, it becomes a line every 10 % (at most one
every 15 s and at least one every 60 s)."""
import sys
import time


def _hms(seconds):
    seconds = int(max(0, seconds) + 0.5)
    h, rest = divmod(seconds, 3600)
    m, s = divmod(rest, 60)
    return "%d:%02d:%02d" % (h, m, s) if h else "%d:%02d" % (m, s)


class Bar:
    WIDTH = 24

    def __init__(self, con, label, total, unit, scale=1):
        """total and done are counted in `unit` after dividing by `scale`
        (e.g. bytes shown as KB: unit "KB", scale 1024)."""
        self.con = con
        self.label = label
        self.total = max(total, 1)
        self.unit = unit
        self.scale = scale
        self.done = 0
        self.t0 = time.time()
        self.last_draw = 0.0
        self.last_line = self.t0
        self.last_pct = -1
        self.open = True
        self._draw(force=True)

    def _text(self, final=False):
        frac = min(1.0, self.done / float(self.total))
        fill = int(frac * self.WIDTH + 0.5)
        el = time.time() - self.t0
        d, t = self.done / float(self.scale), self.total / float(self.scale)
        num = ("%d/%d" if self.scale == 1 else "%.0f/%.0f") % (d, t)
        rate = d / el if el > 0.5 else 0.0
        tail = ""
        if final:
            tail = "  %s" % _hms(el)
        elif rate > 0 and self.unit == "s":
            tail = "  ETA %s" % _hms(t - d)
        elif rate > 0:
            tail = "  %.1f %s/s  ETA %s" % (rate, self.unit, _hms((t - d) / rate))
        return "%-12s [%s%s] %3d%%  %s %s%s" % (self.label, "#" * fill, "." * (self.WIDTH - fill),
                                                int(frac * 100), num, self.unit, tail)

    def _draw(self, force=False, final=False):
        now = time.time()
        if self.con.tty:
            if force or final or now - self.last_draw >= 0.2:
                self.last_draw = now
                line = self._text(final)
                self.con.out.write("\r" + line + " " * max(0, self.con.width - len(line)))
                if final:
                    self.con.out.write("\n")
                self.con.out.flush()
            return
        if self.done >= self.total and not final:
            return
        pct = int(100 * self.done / float(self.total)) // 10 * 10
        if final or force or (pct > self.last_pct and now - self.last_line >= 15) or now - self.last_line >= 60:
            self.last_pct = max(self.last_pct, pct)
            self.last_line = now
            self.con.out.write(self._text(final) + "\n")
            self.con.out.flush()

    def update(self, done=None, add=None):
        if add is not None:
            self.done += add
        if done is not None:
            self.done = done
        if self.open and not self.con.verbose:
            self._draw()

    def close(self):
        """Ends the bar (leaves the last state on screen, with the time)."""
        if self.open:
            self.open = False
            if not self.con.verbose:
                self._draw(final=True)
            if self.con.bar is self:
                self.con.bar = None

    def abort(self):
        """Ends the bar after an error, so that the message starts on a new
        line."""
        if self.open:
            self.open = False
            if not self.con.verbose and self.con.tty:
                self.con.out.write("\n")
                self.con.out.flush()
            if self.con.bar is self:
                self.con.bar = None


class Console:
    def __init__(self, verbose=False, out=None):
        self.out = out or sys.stdout
        self.verbose = verbose
        try:
            self.tty = self.out.isatty()
        except (AttributeError, ValueError):
            self.tty = False
        self.width = 79
        self.bar = None

    def _end_bar(self):
        if self.bar:
            self.bar.abort()

    def step(self, msg):
        """A short plain-language line ("Erasing C: ...")."""
        if not self.verbose:
            self._end_bar()
            self.out.write(msg + "\n")
            self.out.flush()

    def detail(self, line):
        """A log line; shown only with --verbose."""
        if self.verbose:
            self.out.write(line + "\n")
            self.out.flush()

    def warn(self, msg):
        self._end_bar()
        self.out.write("warning: " + msg + "\n")
        self.out.flush()

    def progress(self, label, total, unit, scale=1):
        self._end_bar()
        self.bar = Bar(self, label, total, unit, scale)
        return self.bar

    def result(self, checks):
        """checks: (name, ok) pairs. Prints one line each and returns
        whether all passed."""
        self._end_bar()
        w = max([len(n) for n, _ in checks] + [10])
        for name, ok in checks:
            self.out.write("  %-*s  %s\n" % (w, name, "OK" if ok else "FAIL"))
        self.out.flush()
        return all(ok for _, ok in checks)
