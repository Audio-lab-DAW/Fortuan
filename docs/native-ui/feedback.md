# Feedback from inside the app

Ilja, 27 December 2026: people should be able to press something and give feedback, with "the least amount of work and the
least amount of clicks". So it happens in the app and not on the web page: one press, write, Cmd/Ctrl + Enter.

**Where:** the speech bubble beside ? in the top bar (`top.feedback`, can be hidden like any button), the ? menu, Help > Send
Feedback…, the command palette (`help.feedback`, `help.report`), and "Report an answer…" in the assistant's menu
(`assistant.report`).

**Code:** `native/app/feedback/` (feedback.cpp: what is sent and read; window.cpp: the window), `core/ui/text_area.*` (the text
field of several lines, for any window). Test: `fortuan_native_feedback_test`.

**Rules**
- Nothing goes out before Send, not even a look for new questions. Those are read after a send and kept in the setting
  `feedback.page`; until then the app uses `feedback/public/questions.json`, which is compiled in.
- It talks to the feedback page's server (`feedback/src/worker.js`): POST and DELETE `/api/answers`, GET `/api/page`. The address
  is `feedback::server`. `src` is `app`, or `app-assistant` for an answer of the assistant.
- Version and system are shown on the tick that sends them. Songs are never sent. PRIVACY.md says the same: change both.
- The words are kept (`feedback.draft`) until they have arrived: closing the window, a restart or no connection lose nothing.
- The topic is picked by what is open (note editor, Mixer, Live); one click changes it.
- After the thank-you comes one statement at a time, at most three, never one that was answered before.
