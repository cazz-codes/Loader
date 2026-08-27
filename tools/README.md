// ============================================================================
// cazz - Redefine Loader - Signed Release Workflow
// ============================================================================

The loader uses a **signed manifest** to auto-update and block tampered modules.
An attacker cannot swap in a malicious module or tamper with the manifest without
your private key.

> **THE GOLDEN RULE:** Every time you upload a new module, you MUST also
> upload a freshly signed `manifest.txt`. The loader does NOT look at the module
> directly - it only trusts `manifest.txt`. If you upload just the module and
> forget the manifest, clients will see "Module is UP TO DATE" forever, because
> the manifest still names the old file. Module + manifest = one package. Always
> two uploads.

## Security model

1. You generate an RSA-2048 keypair **once**.
2. Each release: sign the module's SHA-256 and publish `manifest.txt`.
3. The loader downloads `manifest.txt`, verifies the RSA signature with the embedded
   public key, and only accepts a module whose SHA-256 matches the manifest.

## One-time setup (on your machine only)

```
powershell -ExecutionPolicy Bypass -File tools\generate_keys.ps1
```

- Creates `tools\keys\private_key.xml` - **KEEP THIS SECRET. NEVER distribute it.**
- Creates `tools\public_key_blob.h` - copy this into `main.cpp`
  (replace `gPubKey` / `gPubKeyLen`), then rebuild.

> The public key blob embedded in `main.cpp` currently matches
> `tools\keys\private_key.xml`. If you regenerate keys, you MUST copy the new
> blob into `main.cpp` and rebuild, or the loader will reject your manifests.

## On every release (do this EVERY time)

**Step 1 - Upload the module.**
Upload your new module (e.g. as `module.dll`).

**Step 2 - Sign the manifest.**
From the `tools\` folder, run:
```
powershell -ExecutionPolicy Bypass -File .\sign_release.ps1 -DllPath "C:\full\path\to\module.dll"
```
This writes a brand-new `manifest.txt` (the new hash + signature) into the
repo root.

**Step 3 - Upload the new `manifest.txt` (the step people forget).**
Go to your repo -> **Add file -> Upload files** -> overwrite
`manifest.txt` with the new one -> commit to the `main` branch.

**Step 4 - Verify the manifest matches before sharing.**
```
(Get-FileHash "C:\full\path\to\module.dll" -Algorithm SHA256).Hash
```
Open `manifest.txt` with a text editor. The hash on the first line must equal
the hash above. If it matches, you're good to share the loader.

## How the loader treats each case

| Your uploads | What clients see |
|---|---|
| New module + new `manifest.txt` | Downloads and installs new module |
| Only new module, old `manifest.txt` | "UP TO DATE" - new module ignored |
| Only new `manifest.txt`, old module | Redownloads old module (hash mismatch) |
| Neither | "UP TO DATE" (runs current module) |

## Important notes

- `manifest.txt` must be committed to the `main` branch.
- If the loader cannot verify the signature, it refuses to run and exits.
  It never falls back to an unverified module.
- Keep `private_key.xml` off the repo and off any machine you don't trust.
  Add `tools/keys/` to your `.gitignore` if you use git.
