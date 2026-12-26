@echo off
call "D:\Visual Studio IDE\Новая папка (2)\VC\Auxiliary\Build\vcvars64.bat"
cd /d "C:\Users\Радомир\Documents\ImageToASCII"
rc /nologo /i src /fo src\app.res src\app.rc
cl /nologo /utf-8 /EHsc /O2 /Fe:build\ImageToASCII.exe src\main.cpp src\app.res /link /SUBSYSTEM:WINDOWS comdlg32.lib user32.lib gdi32.lib shell32.lib uxtheme.lib
