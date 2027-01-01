# Clear controls (Ilja, 1 Jan 2027)

The bad example: a sign-up form with a tick box that looked ticked and may not have been, and "Inputs are missing or invalid"
with no word on which field. Never that, in the app, in setup, in Settings or on any web page of Fortuan.

1. **State is seen at once.** On and off differ in shape as well as colour: a tick or no tick, knob right or left. Nothing is
   ticked or lit unless it really is on.
2. **What cannot be pressed looks it.** Grey, never the blue of a live control, and nothing happens under the pointer. Pass
   `enabled()` to `drawTick` and `drawSwitch`; use a grey (`theme.dis`) in `drawChoiceCell`.
3. **Grey says why.** Where the reason is not plain from the screen, one line or a tooltip says what is missing
   ("Open song first").
4. **A press always answers.** No silent `return` because a field is empty: say which field, and put the caret in it.
5. **An error names the field and what is wrong with it**, and keeps what was typed. "Wrong name or password", never
   "Invalid input" or "Something went wrong".
6. **What can be pressed looks it**, and what cannot (a title, a done item) does not react to the pointer.

Checked by `python3 tools/native-app/check_clear.py` (vague errors in any source, disabled web buttons that react) and by the
headless check (a tick box or slide switch that cannot be pressed is not blue).
