// ============================================================================
// cazz - Redefine Loader README
// ============================================================================

# Redefine Loader

A native Windows loader (C++ / Win32, MSVC, x64) that downloads, verifies, and injects a signed module into a target process. Everything is self-contained in a single executable with no external runtime dependencies beyond the OS.

---

## Overview

The loader performs four phases, in order:

1. **Self-protection** — anti-debug detection + process hardening before any network or file work.
2. **Authenticity check** — fetches a signed release manifest and verifies its RSA-2048 signature using an embedded public key. Nothing runs if this check fails.
3. **Update handling** — compares the local module's SHA-256 digest against the signed manifest. If stale or missing, it downloads to a temporary file, re-verifies the digest, and atomically replaces the local copy.
4. **Injection** — waits for the target process, then loads the module into it via the standard Win32 remote-loading technique.

---

## How it's made

- **Language / toolchain:** C++17, pure Win32 API, built as a single-file Unicode executable (`/MT` static runtime) with MSVC.
- **No third-party libraries** — everything is implemented against the Windows SDK (including BCrypt, dynamically loaded at runtime).
- **Console UI:** a custom box-drawing interface with Unicode glyphs, per-line color control, typed banner animation, and a live progress bar. The window is locked against resize/close and scrollbars are removed.
- **Entry logic** (in order): debugger check → process hardening → console lock + theme → banner → manifest verification → module update → injection → exit.

---

## Obfuscation & protection layers

### 1. Encrypted string storage (XOR)
Sensitive constants — the module URL, the manifest URL, the target module filename, and the target process name — are never stored as plaintext. Each string is embedded as an XOR-encoded byte array (keyed per byte by a repeating in-memory key) and decoded at runtime just before use. A static string scan of the binary reveals no URLs, paths, or filenames.

### 2. Dynamic API resolution
Core cryptographic APIs are not statically linked. The loader loads `bcrypt.dll` at runtime with `LoadLibraryA` and resolves each function pointer via `GetProcAddress` before use. This avoids hard import-table references to sensitive primitives (SHA-256 hashing, RSA key import, signature verification).

### 3. Embedded public key
The RSA-2048 public key used for signature verification is compiled in as a raw `BCRYPT_RSAPUBLIC_BLOB` byte array. Only the public half of the keypair is ever present in the executable — the private key never ships and is never embedded.

### 4. Anti-debug detection
The loader refuses to continue if a debugger is detected through any of several independent checks:

- `IsDebuggerPresent()` (PEB flag).
- `CheckRemoteDebuggerPresent()`.
- Hardware breakpoints — inspects the thread context for active `DR0`–`DR3` debug registers.
- `NtQueryInformationProcess` process-debug-port probe.
- PEB parsing — checks `BeingDebugged` and the `NtGlobalFlag` heap-flag markers (`FLG_HEAP_ENABLE_TAIL_CHECK` | `FLG_HEAP_ENABLE_FREE_CHECK` | `FLG_HEAP_VALIDATE_PARAMETERS`).

On detection: a short delay, then `ExitProcess(0)`.

### 5. Process hardening
Applied via `SetProcessMitigationPolicy` (resolved dynamically from `kernel32.dll`):

- **Dynamic code policy** — prohibits runtime-generated executable code.
- **Image load policy** — blocks remote images, low-IL images, and prefers `System32` images.
- **Extension point disabler** — blocks AppInit DLLs and other extension points.
- **Signature policy** — enforces Microsoft-only code signing for loaded binaries.
- **Strict handle checks** — invalid-handle exceptions enabled.
- **Control Flow Guard** — enforced in strict mode.
- **SEHOP** — Structured Exception Handler Overwrite Protection.

Plus `SetDefaultDllDirectories` restricted to `System32` + application dir and an empty `SetDllDirectoryW` to close DLL-search-order hijacking.

---

## The signed-manifest update flow

### Manifest format
The manifest is a two-line plaintext file:

```
<sha256 hex, lowercase>
<base64 PKCS#1 v1.5 RSA-2048 signature over the raw 32-byte digest>
```

The signature is made over the digest itself (signing the hash, not the file), using RSA-SHA256.

### Verification pipeline

1. The manifest is fetched from the configured CDN endpoint to a temp path.
2. The loader parses the two lines and checks the digest is a valid 64-char hex string.
3. `verifySignature()`:
   - Base64-decodes the signature.
   - Converts the hex digest to 32 raw bytes.
   - Loads `bcrypt.dll`, imports the embedded `BCRYPT_RSAPUBLIC_BLOB`, and calls `BCryptVerifySignature` with `BCRYPT_PAD_PKCS1` + `BCRYPT_SHA256_ALGORITHM`.
4. If verification fails at any step, the loader prints `Signature VERIFY FAILED` / `Module BLOCKED` and exits with a non-zero code. It never falls back to an unverified or unknown module.

### Update decision

- The loader hashes the local module (if present) with SHA-256 via BCrypt, streaming the file in 64 KiB chunks.
- If `local digest == manifest digest`, the module is **UP TO DATE** and the update is skipped.
- If they differ (stale, missing, or tampered), the loader:
  1. Downloads the release to `<module>.tmp`.
  2. Hashes the temp file and compares against the signed manifest digest.
  3. Only on a match does it delete the old copy and atomically rename the temp file into place.
  4. On any download/hash failure, the temp file is removed and the loader exits.

This design guarantees the only module that ever reaches the injection step is one whose digest was authorized by the signing key — the local copy can be tampered with, swapped, or replaced and the loader will simply re-fetch and repair it, or refuse to run.

### Why a manifest instead of a live API
The manifest is hosted on a static CDN path rather than queried through a rate-limited API. There are no API tokens, no per-user credentials, and no interactive key entry — the loader runs the same for every user. The signature check is the only authority.

---

## Injection

- The target process is located by name via a `CreateToolhelp32Snapshot` process walk (case-insensitive).
- Injection uses the classic Win32 remote load:
  1. `OpenProcess` with VM/CreateThread rights.
  2. `VirtualAllocEx` → `WriteProcessMemory` the absolute module path.
  3. Resolve `LoadLibraryW` from `kernel32.dll` and `CreateRemoteThread` at it.
  4. Wait for the thread, check the returned module handle, then clean up the remote allocation.
- The full absolute path of the module is written, so the target loads the exact verified file from disk.

---

## Failure behavior summary

| Condition | Result |
|---|---|
| Debugger detected | Silent exit, code 0 |
| Manifest unavailable / bad format | `VERIFY FAILED` → blocked, exit 1 |
| Manifest signature invalid | `VERIFY FAILED` → blocked, exit 1 |
| Download fails | `Download FAILED` → exit 1 |
| Downloaded digest mismatch | `hash mismatch` → exit 1 |
| Target process not running | `Process Not Found` warning, injection skipped |
| Injection fails | `Injection FAILED` |

There is intentionally no degraded path: an unverifiable module is never executed.

---

## Building

- Open the solution in Visual Studio (x64, Release configuration).
- Requires the C++ desktop workload; no external packages.
- Output: a single `Redefine.exe` in `x64\Release\`.

The binary is the only file that needs to be distributed to end users. It contains everything required to update, verify, and inject the module at runtime.
