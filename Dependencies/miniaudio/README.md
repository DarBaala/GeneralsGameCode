# miniaudio

The sound library under `MiniaudioAudioDevice` (`Core/GameEngineDevice`), built when `RTS_AUDIO_BACKEND` is `miniaudio`.

- Version: 0.11.26 (`MA_VERSION_MAJOR` 0, `MA_VERSION_MINOR` 11, `MA_VERSION_REVISION` 26)
- Source: https://github.com/mackron/miniaudio, tag `0.11.26`
  - https://raw.githubusercontent.com/mackron/miniaudio/0.11.26/miniaudio.h
  - https://raw.githubusercontent.com/mackron/miniaudio/0.11.26/miniaudio.c
  - https://raw.githubusercontent.com/mackron/miniaudio/0.11.26/LICENSE
- License: public domain (Unlicense) or MIT No Attribution, at the user's choice (see `LICENSE`)
- `miniaudio.h` has one change of ours, marked `NMTEG`: an access violation of Windows inside of `IAudioRenderClient::GetBuffer()`
  or `ReleaseBuffer()` stops the device instead of the game (`ma_device_get_fault()`). The other files are unchanged. The table shows
  the files as downloaded. The build compiles them from here and fetches nothing.

| File | Bytes | SHA-256 |
|---|---:|---|
| `miniaudio.h` | 4,161,918 | `6b376c7fbb1352ba1e0e432ab66069b335ea9405e45cb6c30b97ef0f3c9c3e0e` |
| `miniaudio.c` | 56 | `ab1984bb9804ffd7b0303813595d0b345a8a86c34da1daffc353a14b34102a65` |
| `LICENSE` | 2,597 | `457f1b500e0adf6bc059edddfa78a2f62012e7c3bb43476c20e0bd23b25ba0eb` |
