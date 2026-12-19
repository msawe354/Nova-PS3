# ✦ NOVA PS3

**Experimental Cell interpreter · Vulkan compute · Windows library in English and Russian**

NOVA runs a small subset of static PPC64 test programs in ELF and plain SELF.
BCES00510 reached early PPU startup in a local test. No game frames yet.
The launcher only starts the local NOVA core and
the NOVA Vulkan diagnostic.

[Архитектура и тесты](docs/architecture/overview.md) · [План реализации](ROADMAP.md)

## Сборка для Windows x64

Нужны PowerShell 7, MinGW-w64 с C++23, CMake 3.20+, Ninja, Node.js, tar, .NET Framework 4.8 и драйвер Vulkan.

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
| Запустить диск / Boot disc | Загружает EBOOT.BIN через /dev_bdvd |
| Открыть ELF / SELF | Запускает статический ELF64 BE или открытый SELF без сжатия |
| Тест Vulkan / Vulkan test | Выполняет compute-шейдер и сравнивает 2048 пикселей |
| Убрать из списка / Remove from list | Удаляет запись из библиотеки, сохраняя файлы игры |

## Проверка ядра

```powershell
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
./build/NOVA/nova.exe --elf build/nova-demo.elf
./build/NOVA/nova.exe --elf build/nova-demo.self
```

Тест генерирует ELF с прямой точкой входа. Программа складывает 40 и 2,
записывает номер вызова 3 в r11 и выполняет sc. Ожидаемый вывод — `PPU exit: 42`.

Команда `nova --disc <каталог диска>` проверяет метаданные без запуска игры.
Счётчики encrypted и compressed учитывают только непустые
сегменты PT_LOAD. Проверка цифровой подписи не реализована.

- PPU реализует часть арифметики, переходов и операций с памятью.
  Лимит ELF составляет 64 МиБ адресного пространства и миллион инструкций.
  Загрузчик назначает страницам по 4 КиБ права из PT_LOAD. LV2 поддерживает
  ограниченное выделение и освобождение памяти, запрос PID и выход.
- На Windows x64 JIT компилирует часто выполняемые блоки addi, addis, ori
  и ограниченные циклы bdnz. Для остальных команд используется интерпретатор.
- HLE обрабатывает memcpy, memmove, memcmp и strlen из sys_libc.
  Для одного потока доступны инициализация TLS и базовые операции lwmutex.
  Реализована часть cellSysutil, cellIo и cellAudio. Аудиопорты выделяют
  буферы в памяти PPU. Воспроизведение и уведомления пока недоступны.
  Гостевые экспорты PPU имеют приоритет. Реализована часть статических
  таблиц PRX. Динамическая загрузка модулей прошивки пока недоступна.
- SPU поддерживает IL, AI, LQD, STQD и STOP. Передачи MFC синхронные.
- Vulkan проверяет развёртку A8R8G8B8 и очистку буфера 1280×720.
  Тестовая программа PPU записывает пакет FIFO с цветом и маской.
  Реализованы только методы 0x1d90 и 0x1d94 для полного цвета.
  Медиана 31 отправки измеряет работу с готовым буфером команд.
  Игровые кадры и частота кадров пока недоступны.
- Тест WARP запускается отдельно через CTest на Windows.

[Происхождение кода и порядок независимой реализации](PROVENANCE.md)
