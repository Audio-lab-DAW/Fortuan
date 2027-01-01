# Lab picks and click times

Ilja, 1 Jan 2027: what is picked in a Lab is read without anyone copying it, and every click in a Lab has its time.

- **Off** unless the settings folder holds an empty file named `lab-record` (Mac: `~/Library/Application Support/Fortuan Native/`).
  Only Ilja's Mac mini has it. Delete the file to stop.
- **Written to** `~/Downloads/Fortuan performance reports/Lab picks/`:
  - `picks.json`: what is picked now (Lab settings, ruler per screen, size, and what the web Labs keep).
  - `clicks.jsonl`: one line a click or pick, `{"t": local time to the millisecond, "lab": ..., "what": ...}`.
- Only Labs (Scaling Lab, Artist Name Lab, Sound Lab, the Labs that are pages). No other part of Fortuan is recorded.
- Nothing is sent anywhere. Code: `native/app/frame/lab_record.{h,cpp}`.
