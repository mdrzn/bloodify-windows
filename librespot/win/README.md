# Windows services for librespot

The Windows target uses the same `bm_*` imports as the Mac target. The Blood code still owns the request lifecycle, sign-in flow and cache format.

- `web.c` uses asynchronous WinHTTP. Requests expose redirects to the caller so authorization headers stay with the original host. HTTP and WS without TLS are limited to loopback for Soloist and local tests. WinHTTP handles WebSocket control frames internally. The silence counter measures time since the last data frame, so the library may reconnect an idle notification channel.
- `storage.c` stores sign-in data under `%LOCALAPPDATA%\Bloodify\Credentials` with Windows DPAPI for the current user. The service and account distinguish entries. Cache writes run in order on a worker thread. Cache cleanup only handles regular files with the application's 40-digit hexadecimal names and known extensions.

## Local checks

With Windows Python 3, Clang and the Windows SDK installed, run this from the repository root.

```powershell
python librespot/win/tests/run.py
```

The check compiles a separate C test program, starts an HTTP and WebSocket fixture on loopback and uses a temporary cache directory. It saves and removes a uniquely named DPAPI test entry. It requires no Spotify account and performs no external requests.
