@echo off
chcp 65001 >nul
setlocal

:: Подключаем актуальный PATH пользователя (если компилятор был установлен недавно)
for /f "tokens=2*" %%A in ('reg query "HKCU\Environment" /v Path 2^>nul') do set "USER_PATH=%%B"
if defined USER_PATH set "PATH=%PATH%;%USER_PATH%"

if not exist "build\emulator_web.exe" (
    echo [1/2] Сборка C++ ядра и веб-сервера...
    cmake -B build -G Ninja
    cmake --build build
)

echo [2/2] Запуск веб-интерфейса эмулятора (Вариант 7)...
"build\emulator_web.exe" --open
