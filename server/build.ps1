[CmdletBinding()]
param()
$ErrorActionPreference = 'Stop'
$oldOS, $oldArch, $oldCGO = $env:GOOS, $env:GOARCH, $env:CGO_ENABLED
Push-Location $PSScriptRoot
try {
    $source = Get-Content -LiteralPath main.go -Raw -Encoding UTF8
    if ($source -notmatch 'const version = "(\d+\.\d+\.\d+)"') { throw 'Missing version in main.go' }
    $version = $Matches[1]
    & node ../node_modules/vue-tsc/bin/vue-tsc.js -p web/tsconfig.json
    if ($LASTEXITCODE -ne 0) { throw 'Admin UI type check failed' }
    & node ../node_modules/vite/bin/vite.js build --config web/vite.config.mjs
    if ($LASTEXITCODE -ne 0) { throw 'Admin UI build failed' }
    $out = Join-Path $PSScriptRoot 'dist'
    New-Item -Path $out -ItemType Directory -Force | Out-Null
    $env:CGO_ENABLED = '0'
    foreach ($target in 'windows-amd64','linux-amd64','linux-arm64') {
        $env:GOOS, $env:GOARCH = $target.Split('-')
        $name = "radar-server-$version-$target"
        $binary = if ($target -eq 'windows-amd64') { 'radar-server.exe' } else { $name }
        $path = Join-Path $out $binary
        & go build -buildvcs=false -trimpath -ldflags '-s -w' -o $path .
        if ($LASTEXITCODE -ne 0) { throw "Build failed for $target" }
        $hash = (Get-FileHash -LiteralPath $path -Algorithm SHA256).Hash.ToLowerInvariant()
        [IO.File]::WriteAllText("$path.sha256", "$hash  $binary`n", [Text.Encoding]::ASCII)
        if ($env:GOOS -eq 'linux') {
            $archive = Join-Path $out "$name.tar.gz"
            & tar -czf $archive README.md service.env.example install.sh deploy.sh -C $out $binary "$binary.sha256"
            if ($LASTEXITCODE -ne 0) { throw "Archive failed for $target" }
        } else {
            $archive = Join-Path $out "$name.zip"
            Compress-Archive -LiteralPath $path,"$path.sha256",'README.md','service.env.example' -DestinationPath $archive -Force
        }
        $hash = (Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash.ToLowerInvariant()
        [IO.File]::WriteAllText("$archive.sha256", "$hash  $([IO.Path]::GetFileName($archive))`n", [Text.Encoding]::ASCII)
        Write-Output $archive
    }
} finally {
    $env:GOOS, $env:GOARCH, $env:CGO_ENABLED = $oldOS, $oldArch, $oldCGO
    Pop-Location
}
