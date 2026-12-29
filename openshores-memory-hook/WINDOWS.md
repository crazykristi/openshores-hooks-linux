# A Windows version: notes

Not started. What is needed first: the Windows client 2.0.9.1 (its program folder), and somebody with Windows to test.

## Requirements

- **Missing dependencies are named, all of them at once.** When the launcher or a hook can't start on Windows, the message
  lists every required thing that is missing, not only the first: its name, what it is for, and where to get it. Windows' own
  message names one DLL at a time, or none ("The specified module could not be found"), so the launcher checks before it starts
  the game, and must itself be able to start without them (linked statically, or a small starter that checks first).
- To check: the Visual C++ runtime, each Qt 5 DLL and plugin that is used (and that it is the version and build of the game's own),
  OpenAL, the game itself and that its build is a known one, 64 bits. `ffmpeg` is optional: only videos need it, and the message says so.
- The same list goes to the log, and into the readme and the release notes.
- Test it by taking the dependencies away one by one, and all together.

## What carries over

- With only Qt, without the client's addresses: the settings in the game, the launcher, voices, music and pictures.
- To be found again in the Windows program: every function and position in memory that the other hooks use.
