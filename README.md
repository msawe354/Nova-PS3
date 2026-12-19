# ✦ NOVA PS3

**Experimental Cell interpreter · Vulkan compute · Windows library in English and Russian**

NOVA runs a small subset of static PPC64 test programs. Retail games and SELF
executables cannot boot yet. The launcher only starts the local NOVA core and
the NOVA Vulkan diagnostic.

## Сборка для Windows x64

Нужны PowerShell 7, MinGW-w64 с C++23, Node.js, tar, .NET Framework 4.8 и драйвер Vulkan.

```powershell
./build-native.ps1
./build/NOVA/NovaPS3.exe
```

Скрипт проверяет SHA-256 архивов Vulkan-Headers и glslang, собирает два
исполняемых файла C++ и лаунчер, выполняет проверки PPU и Vulkan.
Папку `build/NOVA` можно переносить целиком. Файл `nova.local` содержит
локальные пути библиотеки. Не публикуй его.

| Управление | Назначение |
| --- | --- |
| Добавить игру / Add game | Добавляет каталог с PS3_GAME. Иллюстрация читается с диска |
| Проверить диск / Inspect disc | Проверяет заголовки PARAM.SFO и EBOOT.BIN через /dev_bdvd |
| Запустить ELF / Run ELF | Запускает простой статический ELF64 BE на PPU |
| Тест Vulkan / Vulkan test | Выполняет compute-шейдер и сравнивает 2048 пикселей |
| Убрать из списка / Remove from list | Удаляет запись из библиотеки, сохраняя файлы игры |

## Проверка ядра

```powershell
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
./build/NOVA/nova.exe --elf build/nova-demo.elf
```

Тест генерирует ELF с прямой точкой входа. Программа складывает 40 и 2,
записывает номер вызова 1 в r11 и выполняет sc. Ожидаемый вывод — `PPU exit: 42`.

- PPU реализует часть арифметики, переходов и операций с памятью.
  Лимит ELF составляет 64 МиБ адресного пространства и миллион инструкций.
  Динамическая линковка, дескрипторы функций и полноценная LV2 отсутствуют.
- SPU поддерживает IL, AI, LQD, STQD и STOP. Передачи MFC синхронные.
- Тест Vulkan проверяет развёртку A8R8G8B8 в RGBA. Командный поток RSX
  и отрисовка игровых кадров пока не реализованы.
- Тест WARP запускается отдельно через CTest на Windows.

[Происхождение кода и порядок независимой реализации](PROVENANCE.md)
