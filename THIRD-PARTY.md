# What is not ours

| Part | Where | From | Licence |
|---|---|---|---|
| Parts of the game's source, and the method of counting a hull's volume | `openshores-linux-hook/src/game/`, `openshores-linux-hook/src/` | Shores of Hazeron, (c) Hazeron Freehold LLC | `LICENSE-Shores-of-Hazeron.txt` |
| The game's headers, fetched when building, not included here | `build/` | [OpenShoresMain](https://github.com/Open-Shores/OpenShoresMain) | the same |
| dr_mp3, dr_flac | `openshores-linux-hook/live-displays/thirdparty/` | David Reid | public domain or MIT-0 |
| stb_vorbis | the same folder | Sean Barrett and others | public domain or MIT |
| Announcer recordings (`voices.pak`) | `openshores-linux-hook/live-displays/voices/` | our own lines, spoken by [Piper voices](https://huggingface.co/rhasspy/piper-voices) ljspeech, norman, cori, bryce, john and kristin, and by [Kokoro-82M](https://huggingface.co/hexgrad/Kokoro-82M) | the Piper voices were trained on public domain recordings; Kokoro is Apache 2.0 |

The launcher uses the Qt 5 (LGPL) and OpenAL of your system; they are not in the AppImage. On Windows it uses those that come with the game; they are not in the zip.
The small Windows starter contains the runtime of GCC (GPL with the runtime library exception) and of mingw-w64.
ffmpeg isn't included. On Windows the launcher can download [a build by gyan.dev](https://github.com/GyanD/codexffmpeg) (GPL) with its licence, after a yes.
The launcher can import advisor voices from Stellaris mods that you have yourself. None are included.

## Inspiration

Inspired by the Drydock library hook by [ShadowVolt](https://github.com/ShadowVolt/drydock-soh) (Natcorvus), which first showed that the running client could be extended this way.
None of its code is used here.
