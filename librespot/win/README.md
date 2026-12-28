# Windows services for librespot

The Windows target uses the same `bm_*` imports as the Mac target. The Blood code still owns the request lifecycle, sign-in flow and cache format.

- `web.c` uses asynchronous WinHTTP. Requests expose redirects to the caller so authorization headers stay with the original host. HTTP and WS without TLS are limited to loopback for Soloist and local tests. WinHTTP handles WebSocket control frames internally. The silence counter measures time since the last data frame, so the library may reconnect an idle notification channel.
- `storage.c` stores sign-in data under `%LOCALAPPDATA%\Bloodify\Credentials` with Windows DPAPI for the current user. The service and account distinguish entries. Cache writes run in order on a worker thread. Cache cleanup only handles regular files with the application's 40-digit hexadecimal names and known extensions.

## Windows client identity

The Windows x64 build identifies itself as Bloodify on Windows in its HTTP user agent. Its protocol messages use Win32 x64, Windows and the x86-64 CPU type. The desktop platform record contains the NT major version and build read by `bm_os_version`. If that information is unavailable, the version fields are omitted. The device identifier and the sign-in flow are unchanged.

The read-ahead option is local to the player. `Song.buffered_piece` returns a view into an existing in-memory buffer up to its next boundary. It cannot initiate a request, read a cache file or move the playback cursor.

For the active track, `Song.preview_cached` can extend the playback buffer one cached piece at a time when at least 100 ms of sound is queued. This path requires only Disk and Journal. It stops at gaps, retains at most a 12 MiB look-ahead window rounded to piece boundaries, and preserves the network reader's 1.25 MiB target. A speculative read that fails validation leaves the cache entry for the normal player to recheck. The next track only contributes its first resident piece.

## Local checks

With Windows Python 3, Clang and the Windows SDK installed, run this from the repository root.

```powershell
python librespot/win/tests/run.py
```

The check compiles a separate C test program, starts an HTTP and WebSocket fixture on loopback and uses a temporary cache directory. It saves and removes a uniquely named DPAPI test entry. It requires no Spotify account and performs no external requests.
