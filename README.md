<div align="center">

# ✦ NOVA PS3

**Experimental PlayStation 3 emulator · C++23**

![Stage](https://img.shields.io/badge/stage-PPU_prototype-745cff?style=for-the-badge)
![CPU](https://img.shields.io/badge/PowerPC-64_bit-00a998?style=for-the-badge)

</div>

## Windows · Лаунчер RU / EN

1. Запусти `build-launcher.cmd` на Windows x64 с .NET Framework 4.8.
2. Распакуй [RPCS3](https://rpcs3.net/download) в `build/engine`, чтобы там лежал `rpcs3.exe`.
3. Открой `build/NovaPS3.exe`. Кнопка **Прошивка** позволяет установить [PS3UPDAT.PUP от Sony](https://www.playstation.com/en-us/support/hardware/ps3/system-software/).
4. Выбери папку своего диска с подкаталогом `PS3_GAME`. После установки прошивки нажми **Играть**.

**EN** switches the launcher to English. Use **Firmware** to install the PUP,
then **Game folder** to select a disc dump and **Play** to start RPCS3.
Language and last folder are saved locally in `build/nova.local`.

Лаунчер запускает отдельный процесс RPCS3. Проверить чтение дисков можно
без эмулятора командой `pwsh -File tests/disc.ps1`.

## Собственное ядро NOVA · Тестовая программа

NOVA исполняет короткую программу из четырёх машинных команд PowerPC.
Она складывает 40 и 2, записывает результат в память по адресу 0x80
и читает его обратно в регистр r4.

```sh
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
./build/nova
```

Ожидаемый вывод — `NOVA PS3 | PPU demo | r4 = 42`.

## Состояние ядра

| Компонент | Реализовано |
| --- | --- |
| PPU | 32 регистра, PC, LR, CTR, CR, addi, addis, ori, lwz, stw, b, cmpi, bc, bclr, bcctr |
| SPU | 128 векторных регистров, 256 КиБ локальной памяти, IL, AI, LQD, STQD, остановка STOP |
| MFC | Синхронные GET и PUT по запросу хоста для выровненных блоков по 16 байт до 16 КиБ |
| Blu-ray | Чтение файлов из папки через /dev_bdvd. Команда `nova --disc <папка>` проверяет заголовки SFO и EBOOT |
| RSX | Отдельный вычислительный шейдер для развёртки текстуры A8R8G8B8 со сторонами, равными степеням двух. Тест Windows на D3D11 WARP |
| Память | Big-endian, проверка границ при чтении и записи слова |
| Диагностика | Ошибки при неизвестной инструкции и невыровненном PC |

## Планы

1. Добавить каналы SPU и очереди команд MFC.
2. Загрузить собственный тестовый ELF64 и реализовать минимальные вызовы LV2.
3. Добавить SPU и вывод первого кадра через RSX/Vulkan.
4. Проверить God of War III и Grand Theft Auto V на воспроизводимых сценах.

Ядро NOVA пока не запускает игры. Первая цель — 30 FPS при 720p, следующая — 60 FPS
с сохранением скорости игры. Измерений пока нет.

Исходный код написан для NOVA. Проект не связан с Sony или командой RPCS3.
Игры, прошивка и ключи в репозиторий не входят.
