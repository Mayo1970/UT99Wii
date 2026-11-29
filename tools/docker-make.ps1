# Runs make by default, or cmake/ctest/powerpc-eabi-* with the rest of the args; `--` runs the rest as a raw command.
$ErrorActionPreference = 'Stop'
$image = if ($env:UT99WII_IMAGE) { $env:UT99WII_IMAGE } else { 'devkitpro/devkitppc:20261102' }
$root = (Resolve-Path (Join-Path $PSScriptRoot '..')).Path
$toolPath = '/opt/devkitpro/devkitPPC/bin:/opt/devkitpro/tools/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin'
$first = if ($args.Count -gt 0) { [string]$args[0] } else { '' }
if ($first -eq 'cmake' -or $first -eq 'ctest' -or $first -like 'powerpc-eabi-*') {
    $cmdArgs = @($args)
} elseif ($first -eq '--') {
    $cmdArgs = @($args | Select-Object -Skip 1)
} else {
    $cmdArgs = @('make') + @($args)
}
# PowerShell 5.1 does not quote native args that contain spaces, so quote them here.
$runArgs = @($cmdArgs | ForEach-Object { if ($_ -match '\s') { '"' + ($_ -replace '"', '\"') + '"' } else { $_ } })
docker run --rm -e "PATH=$toolPath" -v "${root}:/src" -w /src $image @runArgs
exit $LASTEXITCODE
