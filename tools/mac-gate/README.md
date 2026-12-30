# The gate: heavy background work on Ilja's Mac mini

On 30 Dec 2026 at 10:19 the Mac mini (16 GB) froze and threw Ilja out of every program. The system's report of that moment: 54 compilers
of ours at once (9.0 GB), from four builds that did not know of each other, beside the local AI (5.8 GB). All programs together
wanted 32 GB. The screen's own process got no turn for 40 seconds, and macOS ended the whole session. So:

**Every heavy job on the Mac mini goes through the gate. GitHub's Macs come first whenever they can do it.**

    ~/.fortuan-gate/heavy --name "what it is" -- command ...
    ~/.fortuan-gate/gate.py status

| Rule | Value |
|---|---|
| Jobs at once | 1; the next one waits (`--wait` minutes, 8 unless given) |
| Compilers at once | 4, whatever `-j` says; the others are held. 2 with `--now` |
| Memory of a job | 6 GB, `--mem` for less |
| Priority | macOS's background class: the small cores and slow disk access only |
| Starts only with | 45 % of memory free, less than 2 GB swapped out, 12 GB of disk free, the local AI out of memory |
| Ilja at the Mac (10 min) | no start; a running job is paused, and ended after 20 min |
| `--now` | only when Ilja is waiting for this very result |

Exit code **75**: the gate did not start the job, or stopped it. Use GitHub's Mac or try later; never go around it.

**The watchdog** (LaunchAgent `com.fortuan.gate`) looks every 5 seconds. It ends our job when free memory falls below 25 %, unloads the local AI
when a job wants in, memory is short or Ilja needs it, and holds back builds that did not come through the gate, also those of a chat Ilja works
in: all of them together get 2 compilers at background priority (1 beside a job), the others are held until it is their turn. They are ended only
when memory or disk stays short. It never touches a program Ilja started, or an app.

**GitHub's runner** calls `runner-start.sh` before each job, so `machine: own` and `own-quiet` pass the same gate. Refused = the job fails
with the reason; start it with `machine: github`.

Log: `~/.fortuan-gate/gate.log`. Close the gate for everything: `echo "reason" > ~/.fortuan-gate/closed`; delete the file to open it.
Change it here, run `test_gate.py` (made-up readings, sleeping stand-ins, about a minute), then `install.sh`. The numbers are at the top of `gate.py`.
