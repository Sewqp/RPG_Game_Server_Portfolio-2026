@echo off
setlocal
call "%ProgramFiles%\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 || exit /b 1
set "MYSQL=%ProgramFiles%\MySQL\MySQL Server 8.0"
set "VCP=%USERPROFILE%\Desktop\vcpkg\installed\x64-windows"
set "ROOMS=game_server\Room.cpp game_server\RoomManager.cpp"
if "%1"=="before" set "ROOMS="
set "FLAG=/DCHECK_FIXED"
if "%1"=="before" set "FLAG="
cl /nologo /MP /MD /EHsc /utf-8 /std:c++20 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS %FLAG% /Igame_server /I"%MYSQL%\include" /I"%VCP%\include" "%~dp0regression.cpp" game_server\IocpCore.cpp game_server\SessionManager.cpp game_server\RingBuffer.cpp game_server\PacketBufferPool.cpp game_server\Redismanager.cpp %ROOMS% /Fe:check.exe /link /LIBPATH:"%MYSQL%\lib" /LIBPATH:"%VCP%\lib" ws2_32.lib libmysql.lib hiredis.lib || exit /b 1
if "%1"=="before" exit /b 0
cl /nologo /MP /MD /EHsc /utf-8 /std:c++20 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Igame_server /I"%MYSQL%\include" /I"%VCP%\include" game_server\*.cpp /Fe:server-build.exe /link /LIBPATH:"%MYSQL%\lib" /LIBPATH:"%VCP%\lib" ws2_32.lib libmysql.lib hiredis.lib mswsock.lib
