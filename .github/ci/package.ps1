param(
    [Parameter(Mandatory)] [string] $VtkDir
)

$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

# Use a private NSIS compiler so packaging does not depend on the runner's version.
curl.exe --fail --location --retry 3 --silent --show-error --output nsis.zip `
    'https://downloads.sourceforge.net/project/nsis/NSIS%203/3.13/nsis-3.13.zip'
if ((Get-FileHash nsis.zip -Algorithm SHA256).Hash -ne 'ba63dffc4410ee89193e1cb5a41989991bd77c61068da17e3156d136b7b0b3d8') {
    throw 'Unexpected NSIS SHA-256'
}
Expand-Archive -LiteralPath nsis.zip -DestinationPath . -Force

$licenses = New-Item -ItemType Directory -Force -Path AeroLab/licenses
Copy-Item -Recurse -Force "$VtkDir/share/licenses/VTK" $licenses
Copy-Item nsis-3.13/COPYING "$licenses/NSIS.txt"
foreach ($license in 'LGPL-3.0-only.txt', 'GPL-3.0-only.txt') {
    curl.exe --fail --location --retry 3 --silent --show-error --output "$licenses/$license" `
        "https://raw.githubusercontent.com/qt/qtbase/v$env:QT_VERSION/LICENSES/$license"
}

cmake -E tar cf AeroLab-windows-x64.zip --format=zip -- AeroLab
& .\nsis-3.13\makensis.exe /V2 /NOCD "$PSScriptRoot\portable.nsi"
