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
| Compilers at once, nobody at the Mac (5 min) | all 10 cores less what other programs use, normal priority |
| Compilers at once, Ilja at the Mac | what Ilja's programs leave, less 2 spare cores: 1 to 6, looked at every second; less at once when Ilja needs more, back up over a few seconds. The others are held, whatever `-j` says |
| Memory gets short (under 35 % free) | 2 compilers |
| Memory of a job | 6 GB, `--mem` for less |
| Priority beside Ilja | macOS's background class: the 6 small cores and slow disk access only |
| Starts only with | 45 % of memory free, less than 2 GB swapped out, 12 GB of disk free, the local AI out of memory |
| Local AI (6 GB, never beside a job) | loads with 55 % of memory free, 70 % beside Ilja; then works the part of the time `room.json` gives it |

Exit code **75**: the gate did not start the job, or stopped it. Use GitHub's Mac or try later; never go around it.

**The watchdog** (LaunchAgent `com.fortuan.gate`) looks every 5 seconds, every second while something of ours runs, and writes what is free to `room.json`. It ends our job when free memory falls below 25 %, unloads the local AI
when a job wants in, memory is short or Ilja needs it, and holds back builds that did not come through the gate, also those of a chat Ilja works
in: all of them together get what is free (1 beside a job), the others are held until it is their turn. They are ended only
when memory or disk stays short. It never touches a program Ilja started, or an app.

**GitHub's runner** calls `runner-start.sh` before each job, so `machine: own` and `own-quiet` pass the same gate. Refused = the job fails
with the reason; start it with `machine: github`.

Log: `~/.fortuan-gate/gate.log`. Close the gate for everything: `echo "reason" > ~/.fortuan-gate/closed`; delete the file to open it.
Change it here, run `test_gate.py` (made-up readings, sleeping stand-ins, about a minute), then `install.sh`. The numbers are at the top of `gate.py`.
