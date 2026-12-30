# Fortuan: privacy policy

Fortuan has no account, no advertising and no analytics. Songs, recordings and settings stay on your computer, unless you connect a cloud of your own (below).
The makers of Fortuan receive nothing from the app unless you press Send in its Feedback window, ask for a tutorial from the ? menu's search (or choose to always tell them), tick "Send crash report" in the window that comes after a crash (it starts unticked), or say yes when it offers to report sound gaps or slow pictures. The same feedback can be sent on a web page ([below](#feedback)).

Fortuan goes online only for the things below. As with any download, the service that answers sees your IP address.

| When | Where to | What is sent | How to turn it off |
| --- | --- | --- | --- |
| Looking for a new version: at start and at most every four hours while it runs | GitHub (`github.com`) | A plain request for the version list. Nothing about you, your computer or your songs | Settings > General > "Look for new versions by itself" |
| Installing an update or going back to an older version, when you click it | GitHub | A plain download request | Don't click it |
| Getting an AI model or the Cortex training helper, when you first use a feature that needs it (stem splitting, voices, Cortex, searching your samples by how they sound) | GitHub and Hugging Face (`huggingface.co`) | A plain download request. The model then runs on your computer; your audio and what you type in the sample search are not uploaded | Don't use the feature |
| Looking for makers' logos: after a look for plug-ins | The web site of each well-known maker whose plug-ins you have (the sites are listed in `native/app/plugins/plug_catalog.txt`), once per maker, and GitHub (`raw.githubusercontent.com`) once a week for a newer list of well-known plug-ins | A plain request for the site's page and its icon, or for the list. Nothing about you, your computer, your songs or which plug-ins you have; a maker's site can tell that somebody who has one of its plug-ins uses Fortuan | Settings > Plug-ins > "Look online for makers' logos" |
| Searching and getting sounds in the Browser's Splice tab, once you signed in there | Splice (`mcp.splice.com`, and the file store it names for a sound you get; the sign-in happens on Splice's own page in your web browser) | What you search for, the sound you ask for, and the key of your sign-in, which stays in your Mac's Keychain or the Windows Credential Manager. Never your password, your songs or your own sounds. Splice's own [privacy policy](https://splice.com/privacy) applies there | Don't sign in, or Splice tab > Options > "Sign out of Splice". The Splice sounds already on your computer are listed without a sign-in |
| Getting a free plug-in from the shelf or from the list your Mac took along, or switching on Windows plug-ins (Fortuan OS only), when you click it | GitHub (`github.com`), and Ubuntu's archive (`snapshot.ubuntu.com`) for Wine | A plain download request | Don't click it |
| Keeping songs in a cloud of your own, once you connected a server in File > Cloud | The address you typed: your Nextcloud, NAS or own server. Nothing goes to us or anybody else | The songs you save, their names, the time and the name of your computer, and the key of that sign-in, which stays in your Mac's Keychain or the Windows Credential Manager. With a folder as the place, Fortuan sends nothing: the folder's own program does | File > Cloud > Disconnect, or "Keep song out of cloud" for one song |
| Sending feedback in the app, when you press Send (or answer its one-click question after that) | The feedback page's server on Cloudflare (`workers.dev`) | What you wrote, the topic you picked, your email or name if you gave one, and Fortuan's version with your system's name and version, unless you untick them, and a screenshot if you took one: only the part of Fortuan's own window you drew a box around. The newest questions come back. Never your songs, sounds or settings | Don't press Send. Opening the window sends nothing |
| A search in the ? menu that finds no tutorial: when you press "Ask for tutorial" or "Ask for it", or by itself once you chose "Always tell makers" | The same server on Cloudflare | The words you typed (mail addresses, paths and long numbers are taken out) and Fortuan's version. No name, no system, nothing about your songs | Nothing is sent unless you press or choose it. Settings > General > "Send searches without tutorial" |
| Sending a crash report, when Fortuan starts after a crash and you press Safe mode or Start normally. If there is no connection, it is sent at the next start | The same server on Cloudflare | Where in the program it happened, your last 64 steps (commands and kinds of edits, such as "edit: Volume"), how many tracks were open, Fortuan's version, your system's name and version, your graphics chip, and what you wrote in that window. Names of tracks, clips and sections are taken out; no songs, sounds, files or memory. "Show report" shows all of it first | Nothing is sent unless you tick "Send crash report" there or in Settings > General > "Send crash reports" |
| Sending a performance report, when Fortuan had many sound gaps or slow pictures and you press Send. It asks at most once a day, while nothing plays | The same server on Cloudflare | How many gaps or slow pictures in how many minutes, and the same as in a crash report: your last 64 steps without names, how many tracks were open, Fortuan's version, your system and your graphics chip. "Show" shows all of it first | Nothing is sent unless you press Send or choose "Always" in Settings > General > "Performance reports". "Never" stops the question too |
| Using your phone as the microphone of room correction, when you pick Your Phone there | A small server on Cloudflare (`workers.dev`), which passes it on from the phone to your computer | What the phone hears while you measure, and which spot comes next. Locked on the phone and opened in Fortuan: the server can't read it and keeps nothing | Don't pick Your Phone |
| Playing in time with other music apps over Ableton Link, once you set it to Enabled | Only the network you are on: every device there that uses Ableton Link. Nothing goes to the internet | The tempo, the beat, whether you play, the name "Fortuan" and your computer's address on that network. Never your songs or your name | It is Disabled until you change it: Settings > Record and MIDI > "Ableton Link" |
| Sharing sound with those apps over Ableton Link Audio, once you set that to Enabled too | Only the network you are on: apps there that choose to listen. Not encrypted, and nothing goes to the internet | The sound of your mix ("Main") and of the tracks you add, with their names | It is Disabled until you change it. In Transport > "Ableton Link…" you choose what is sent |
| Talking to the assistant, if you set it up with an online AI service | The service you chose: Anthropic, Google Gemini, Groq, OpenRouter, OpenAI, or an address you typed in | Your messages, what the assistant needs to know about the open song to answer, and your API key for that service | Don't set up a service, or choose Ollama, which runs on your computer |

API keys are kept in the Windows Credential Manager or the Mac's Keychain; on Linux in the file `~/.config/Fortuan Native/keys.json`, which only you can read.
On Linux the app does not look for new versions by itself.

## Feedback

What you send in the app or on the feedback page is kept with the day and time and where it came from (the app, or which link): what you wrote, what you ticked, and an email or name if you gave one. Your IP address is not kept, and there are no cookies, ads or tracking.

Settings > Developer > "Record what I do" (off unless you switch it on) keeps a log of presses, keys, commands and edits with their new values, messages, slow pictures and sound gaps in Fortuan's settings folder, 40 MB at most. It is never sent. What you type, names of songs, tracks and clips, and sound are not in it.

Screenshots are kept for 180 days and crash reports for a year at most, then they are deleted. Only the makers of Fortuan can see them.
An email or name is deleted after a year. You can take an answer back right after sending it, in the app and on the page; later, open an issue with its words and the day.
Crash and performance reports are read by a program that puts the same ones together, and an AI helps to repair what it finds. Fortuan is made in public, so the names of the program's functions, the kinds of steps, the version and the kind of computer (such as "mac-arm64") can appear there. What you wrote never does.
Your computer remembers which reports it sent, so that Fortuan can tell you when one is fixed. That is looked up on your computer; nothing is sent for it.
An AI helps to group the answers, and one may be quoted without saying who wrote it. The page and the answers are on Cloudflare, which sees your IP address as any web host does ([its policy](https://www.cloudflare.com/privacypolicy/)).

## Other programs and services

Plug-ins you install yourself (VST3, CLAP, LV2) are other companies' programs and follow their own policies.

The services' own policies: [GitHub](https://docs.github.com/en/site-policy/privacy-policies/github-general-privacy-statement),
[Hugging Face](https://huggingface.co/privacy), [Anthropic](https://www.anthropic.com/legal/privacy), [Google](https://policies.google.com/privacy),
[Groq](https://groq.com/privacy-policy), [OpenRouter](https://openrouter.ai/privacy), [OpenAI](https://openai.com/policies/privacy-policy).

Questions: open an [issue](https://github.com/Fortuan421/Fortuan/issues).
