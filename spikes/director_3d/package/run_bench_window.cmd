@echo off
rem Interactive-window measurements on this PC: startup, idle CPU with the 3D scene open, orbit frame times,
rem rendering while minimized, memory before/after unloading the 3D module. Writes test_output\lab_bench.json
cd /d "%~dp0"
if not exist test_output mkdir test_output
start /wait "" director_lab.exe --bench 10 "%CD%\test_output\lab_bench.json"
type test_output\lab_bench.json
