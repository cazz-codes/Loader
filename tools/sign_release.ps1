# ============================================================================
# cazz - Redefine Loader | Sign Release Script
# ============================================================================

# Signs a release module and writes manifest.txt to the repo root.
# Commit manifest.txt to your repo (main branch) whenever you publish a new module.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File tools\sign_release.ps1 -DllPath "C:\path\to\module.dll"
#
# manifest.txt format (two lines):
#   <sha256 hex, lowercase>
#   <base64 PKCS#1 v1.5 signature over the raw 32-byte digest>

param(
    [Parameter(Mandatory = $true)][string]$DllPath,
    [string]$KeyPath = (Join-Path $PSScriptRoot "keys\private_key.xml"),
    [string]$OutPath = (Join-Path $PSScriptRoot "..\manifest.txt")
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path -LiteralPath $DllPath)) {
    throw "Module not found: $DllPath"
}
if (-not (Test-Path -LiteralPath $KeyPath)) {
    throw "Private key not found: $KeyPath  (run generate_keys.ps1 first)"
}

$rsa = [System.Security.Cryptography.RSACryptoServiceProvider]::new()
$rsa.PersistKeyInCsp = $false
$rsa.FromXmlString((Get-Content -LiteralPath $KeyPath -Raw))

$sha = [System.Security.Cryptography.SHA256]::Create()
$fileBytes = [System.IO.File]::ReadAllBytes($DllPath)
$digest = $sha.ComputeHash($fileBytes)

$hex = [System.BitConverter]::ToString($digest).Replace("-", "").ToLowerInvariant()

$sig = $rsa.SignHash($digest, [System.Security.Cryptography.CryptoConfig]::MapNameToOID("SHA256"))
$sigB64 = [System.Convert]::ToBase64String($sig)

$content = $hex + "`n" + $sigB64
Set-Content -LiteralPath $OutPath -Value $content -Encoding ASCII
Write-Host "[+] Manifest written: $OutPath"
Write-Host "    digest    : $hex"
Write-Host "    signature : $($sigB64.Substring(0, 24))..."
Write-Host ""
Write-Host "Next: commit manifest.txt and share the loader"
