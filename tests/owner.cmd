@echo off
setlocal
call "%ProgramFiles%\Microsoft Visual Studio\18\Community\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64 || exit /b 1
set "MYSQL=%ProgramFiles%\MySQL\MySQL Server 8.0"
set "VCP=%USERPROFILE%\Desktop\vcpkg\installed\x64-windows"
cl /nologo /MP /MD /EHsc /utf-8 /std:c++20 /DNOMINMAX /D_CRT_SECURE_NO_WARNINGS /Igame_server /I"%MYSQL%\include" /I"%VCP%\include" "%~dp0owner.cpp" game_server\IocpCore.cpp game_server\SessionManager.cpp game_server\RingBuffer.cpp game_server\PacketBufferPool.cpp game_server\RedisManager.cpp game_server\Session.cpp game_server\SyncWorker.cpp game_server\Packethandler.cpp game_server\Room.cpp game_server\RoomManager.cpp /Fe:owner.exe /link /LIBPATH:"%MYSQL%\lib" /LIBPATH:"%VCP%\lib" ws2_32.lib libmysql.lib hiredis.lib mswsock.lib
exit /b %ERRORLEVEL%
