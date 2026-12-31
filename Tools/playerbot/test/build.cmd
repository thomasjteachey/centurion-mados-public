@echo off
rem Builds PlayerbotFightTest.exe into the folder given.
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d %~dp0..\..\..
cl /nologo /EHsc /O2 /Zi /std:c++17 /Zc:lambda /bigobj /MP2 /D_CRT_SECURE_NO_WARNINGS /DNOMINMAX /I. /IWoW\Source\Playerbot /IWoW\Source\Playerbot\Host /IWoW\Source\Playerbot\Shared WoW\Source\Playerbot\PlayerbotDecisions.cpp Tools\playerbot\test\PlayerbotFightTest.cpp /Fo%1\ /Fd%1\ /Fe%1\PlayerbotFightTest.exe
