# Run from the Release build tree after cmake --install.
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true

$package = "$PWD\AeroLab"
foreach ($file in 'AeroLab.exe', 'examples/Nozzle.stl', 'examples/Manta.stl', 'platforms/qwindows.dll',
                  'msvcp140.dll', 'vcruntime140.dll', 'vcomp140.dll') {
    if (-not (Test-Path -LiteralPath "$package/$file" -PathType Leaf)) {
        throw "Missing runtime file: $file"
    }
}

# The software OpenGL bundled with Qt lacks the GLSL 1.50 support VTK needs.
$uri = 'https://github.com/pal1000/mesa-dist-win/releases/download/26.3.1/mesa3d-26.3.1-release-msvc.7z'
Invoke-WebRequest -Uri $uri -OutFile mesa.7z -MaximumRetryCount 2
if ((Get-FileHash mesa.7z -Algorithm SHA256).Hash -ne '64e84cf13d67dd354640bf443ed0445e6a83afd06a5729f0750b3744d633b3f1') {
    throw 'Unexpected Mesa SHA-256'
}
cmake -E tar xf mesa.7z -- x64/opengl32.dll x64/libgallium_wgl.dll

# Isolate the installed runtime from the Qt and VTK development directories.
$ctest = (Get-Command ctest).Source
Copy-Item "$env:QT_ROOT_DIR/bin/Qt6Test.dll" Release
$env:PATH = "$package;$PWD\x64;$env:SystemRoot\System32;$env:SystemRoot"
$env:QT_PLUGIN_PATH = $package
$env:QML2_IMPORT_PATH = "$package\qml"
$env:QT_OPENGL = 'software'
$env:QT_OPENGL_DLL = "$PWD\x64\opengl32.dll"
$env:GALLIUM_DRIVER = 'llvmpipe'
$env:LP_NUM_THREADS = '2'
$env:QT_SCALE_FACTOR = '0.75'
$env:AEROLAB_SCREENSHOTS = (New-Item -ItemType Directory -Force -Path screenshots).FullName
& $ctest -C Release -L gui --no-tests=error --output-on-failure -j 1
