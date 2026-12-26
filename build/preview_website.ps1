# preview_website.ps1 - a small web server for the folder above, on this computer only. Started by preview_website.cmd. C4D_NO_BROWSER=1: do not open the browser.
$ErrorActionPreference = 'Stop'
$root = [IO.Path]::GetFullPath((Join-Path $PSScriptRoot '..')).TrimEnd('\') + '\'
$types = @{ '.html' = 'text/html; charset=utf-8'; '.css' = 'text/css'; '.js' = 'text/javascript'; '.json' = 'application/json'; '.svg' = 'image/svg+xml'; '.webp' = 'image/webp'; '.jpg' = 'image/jpeg'; '.png' = 'image/png'; '.woff2' = 'font/woff2'; '.pdf' = 'application/pdf'; '.zip' = 'application/zip'; '.txt' = 'text/plain' }
$server = $null
foreach ($port in 4173..4192) {
  $server = New-Object Net.HttpListener; $server.Prefixes.Add("http://localhost:$port/")
  try { $server.Start(); break } catch { $server.Close(); $server = $null }
}
if (-not $server) { Write-Host ' No free port between 4173 and 4192.'; exit 1 }
$url = "http://localhost:$port/index.html"
Write-Host ''; Write-Host " The website is open at $url"; Write-Host ' Close this window to stop it.'
if (-not $env:C4D_NO_BROWSER) { Start-Process $url }
while ($server.IsListening) {
  $c = $server.GetContext(); $r = $c.Response
  try {
    $rel = [Uri]::UnescapeDataString($c.Request.Url.AbsolutePath).TrimStart('/'); if ($rel -eq '' -or $rel.EndsWith('/')) { $rel += 'index.html' }
    $file = [IO.Path]::GetFullPath([IO.Path]::Combine($root, $rel))
    if ($file.StartsWith($root, [StringComparison]::OrdinalIgnoreCase) -and [IO.File]::Exists($file)) {
      $type = $types[[IO.Path]::GetExtension($file).ToLower()]; if (-not $type) { $type = 'application/octet-stream' }
      $r.ContentType = $type; $s = [IO.File]::OpenRead($file)
      try { $r.ContentLength64 = $s.Length; if ($c.Request.HttpMethod -ne 'HEAD') { $s.CopyTo($r.OutputStream) } } finally { $s.Close() }
    } else { $r.StatusCode = 404 }
  } catch { } finally { try { $r.Close() } catch { } }
}
