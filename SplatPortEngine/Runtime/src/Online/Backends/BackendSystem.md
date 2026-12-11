## Online Multi-Backend System

Each online/offline backend is self-contained inside its own dedicated folder and owns its complete implementation (session/auth, config/UI, and packet/socket routing).

Currently registered built-in backends:

- `offline`: disables all online services and network communication.
- `splatpc-server`: connects to a [SplatPc-Server](https://github.com/lgicbd/SplatPc-Server) instance using its mandatory `SPRT` UDP router (no direct P2P), NEX sign-in, matchmaking, virtual NAT check, BOSS schedules, and HTTP friends/presence.

### Selection & Configuration

- **At launch:** when no backend is saved in `settings.ini` (or when *"Show backend selection popup on next launch"* is checked), the startup popup lets the user choose the backend (`online_backend`), edit launch-only settings (such as username), and save to `settings.ini`.
- **In-game (`Esc` -> `Online Account`):** switching backends during gameplay is disabled for safety. The tab shows the active backend, displays launch-only settings in read-only mode, and provides the **"Show backend selection popup on next launch"** (`online_prompt_on_launch`) toggle.
- **Environment overrides:** `SPLATPORT_ONLINE_BACKEND=<id>` selects a backend at boot; `SPLATPORT_OFFLINE=1` forces `offline`.

### Adding a New Backend

1. Create a dedicated folder for the backend:
   - Headers: `Runtime/include/Online/Backends/<BackendName>/` (e.g. `Pretendo/PretendoBackend.hpp` + any internal headers such as router/NEX/friends)
   - Sources: `Runtime/src/Online/Backends/<BackendName>/` (CMake automatically discovers all `.cpp` files via `GLOB_RECURSE`)
2. Inherit from `SplatPortEngine::Runtime::Online::Backends::OnlineBackend` and provide `static BackendDescriptor Descriptor()`.
3. Register it in `OnlineBackendRegistry::EnsureBuiltInsRegistered()` (`Runtime/src/Online/OnlineBackendRegistry.cpp`) with one line:
   `RegisterLocked<Backends::<BackendName>::<BackendClass>>();`

Anti-cheat and integrity checks belong on the backend's router/server (optionally paired with a per-version build key via `SPLATPORT_APP_VERSION`), rather than client-side file-hash manifests.

### Performance Notes

- `OnlineManager::IsOnline()` reads a cached `std::atomic<bool>` (zero mutex, zero virtual call).
- `OnlineManager::ActiveBackend()` reads a cached `std::atomic<OnlineBackend*>` (zero mutex on the steady-state path, single virtual dispatch).
- Virtual call overhead (~1–3 ns) is negligible relative to network socket syscalls and game tick rates.
