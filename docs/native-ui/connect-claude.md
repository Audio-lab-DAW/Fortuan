# Connect Claude: the user's own Claude works on the open song

Ilja, 30 Dec 2026: any user should connect Claude with as few clicks as possible and use their Claude plan, not an API key.

Code: `native/app/ai/connect.h/.cpp` (the line), `AiServices::addToClaude…` (ai.cpp), `ConnectView` (screens.cpp),
`Assistant::external` (a call from outside is one of the assistant's own: same tools, shown in the chat, one undo step).

## The clicks

| | Clicks | What happens |
|---|---|---|
| Claude's desktop app | 2 | Help > Connect Claude… > **Add to Claude**, then **Install** in Claude. No restart, no file to find |
| Claude Code | 1 | **Add to Claude Code** (only shown where Claude Code is found); runs `claude mcp add --scope user` |

The API key assistant stays ("Use API key instead").

## How it runs

    Claude  --MCP over stdio-->  Fortuan started with --mcp <settings>/claude  --127.0.0.1 + token-->  the open app

- The extension (`.mcpb`) holds only a manifest and a few lines of Node (Claude brings its own) that start Fortuan with
  `--mcp`. Where Fortuan is comes from `claude/program.txt`, rewritten at every start, so updates need no new extension.
- `claude/link.json` (port, random token) is readable by the user only and is removed when the app quits or disconnects.
  A wrong token gets no answer. The port is bound to this computer.
- `claude/tools.json` lets Claude list the tools while Fortuan is closed; the first call opens it.
- One call at a time. One that takes longer than 50 s (listening to a song) answers "still working"; `get_result` fetches it.
- Off until the user adds Fortuan to Claude. Idle: one sleeping thread, no timers, no frames.

## Anthropic's rules (read 30 Dec 2026)

[Legal and compliance](https://code.claude.com/docs/en/legal-and-compliance): a third-party app may not offer a Claude.ai login or
send requests with a user's plan credentials. This design does neither: Claude is the program that asks, Fortuan only answers.

## Chat inside Fortuan

Help > Connect Claude… > **Chat here**. Each question runs the user's own, unmodified Claude Code (`claude -p`, `ai/plan_chat.*`)
with no built-in tools and only Fortuan's song tools, so this chat can touch the open song and nothing else. Signing in is Claude
Code's own (`claude auth login`, Anthropic's page in the browser); its sign-in ways are left as they are, Fortuan never touches a
token, and usage is the user's own. Claude Code's name is not used in a product or feature name. One answer is one undo step.

Anthropic requires the maker of a product that runs Claude Code to agree to the
[Commercial Terms](https://www.anthropic.com/legal/commercial-terms). **Ilja agreed on 30 Dec 2026** (decision card, "I agree").

Clicks: **Chat here** (1), then Anthropic's page in the browser the first time. Without Claude Code the button opens its install page.

## Not tried yet

- The install on a real Mac or Windows computer with Claude's desktop app.
- The Microsoft Store build (its settings folder may not be where a program outside the package looks).
- Chat here on a real Mac or Windows computer (sign-in included).
- Claude's desktop app has no Linux version in its extension list: on Linux only Claude Code.
