# ============================================================================
# cazz - Redefine Loader | Key Generation Script
# ============================================================================

# Generates an RSA-2048 keypair for signing module releases.
# The PRIVATE key stays on this machine only - never distribute it.
# The PUBLIC key is written to a C header for embedding in the loader.

param(
    [string]$OutDir = (Join-Path $PSScriptRoot "keys")
)

$ErrorActionPreference = "Stop"
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null

$rsa = [System.Security.Cryptography.RSACryptoServiceProvider]::new(2048)
$rsa.PersistKeyInCsp = $false

# Export private key (PKCS#1 PEM-ish via ToXmlString - keep safe)
$privXml = $rsa.ToXmlString($true)
$privPath = Join-Path $OutDir "private_key.xml"
Set-Content -Path $privPath -Value $privXml -Encoding ASCII
Write-Host "[+] Private key saved (KEEP SECRET): $privPath"

# Build a BCRYPT_RSAPUBLIC_BLOB so the loader can import it directly.
$pub = $rsa.ExportParameters($false)
$exp = [byte[]]$pub.Exponent
[Array]::Reverse($exp)          # .NET exponent is little-endian; blob wants big-endian
$mod = [byte[]]$pub.Modulus      # .NET modulus is already big-endian

$bitLen = $mod.Length * 8
$cbExp  = $exp.Length
$cbMod  = $mod.Length

$ms = [System.IO.MemoryStream]::new()
$bw = [System.IO.BinaryWriter]::new($ms)
$bw.Write([UInt32]0x31415352)   # 'RSA1' -> BCRYPT_RSAPUBLIC_MAGIC
$bw.Write([UInt32]$bitLen)
$bw.Write([UInt32]$cbExp)
$bw.Write([UInt32]$cbMod)
$bw.Write([UInt32]0)            # cbPrime1 (part of BCRYPT_RSAKEY_BLOB header)
$bw.Write([UInt32]0)            # cbPrime2 (part of BCRYPT_RSAKEY_BLOB header)
$bw.Write($exp)
$bw.Write($mod)
$bw.Flush()
$blob = $ms.ToArray()

# Emit C array
$sb = New-Object System.Text.StringBuilder
$sb.AppendLine("static const unsigned char gPubKey[] = {") | Out-Null
for ($i = 0; $i -lt $blob.Length; $i++) {
    $sb.AppendFormat("0x{0:X2}, ", $blob[$i]) | Out-Null
    if (($i + 1) % 12 -eq 0) { $sb.AppendLine() | Out-Null }
}
$sb.AppendLine("};") | Out-Null
$sb.AppendLine("static const size_t gPubKeyLen = sizeof(gPubKey);") | Out-Null

$hPath = Join-Path $OutDir "public_key_blob.h"
Set-Content -Path $hPath -Value $sb.ToString() -Encoding ASCII
Write-Host "[+] Public key blob header: $hPath"
Write-Host "[+] Blob length: $($blob.Length) bytes"
Write-Host ""
Write-Host "Copy the contents of public_key_blob.h into main.cpp (replace gPubKey/gPubKeyLen),"
Write-Host "then delete public_key_blob.h and keep only private_key.xml on your machine."
