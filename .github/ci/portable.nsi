Unicode true
RequestExecutionLevel user
SilentInstall silent
Name "AeroLab"
OutFile "AeroLab-windows-x64-portable.exe"
SetCompressor zlib

Section
    # NSIS removes this per-process directory when the launcher exits.
    InitPluginsDir
    SetOutPath "$PLUGINSDIR\AeroLab"
    File /r "AeroLab\*"
    ExecWait '"$OUTDIR\AeroLab.exe"' $0
    IfErrors 0 +2
    StrCpy $0 1
    SetOutPath "$TEMP"
    SetErrorLevel $0
SectionEnd
