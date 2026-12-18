<div align="center">

# ✦ NOVA PS3

**Experimental PlayStation 3 emulator · C++23**

![Stage](https://img.shields.io/badge/stage-PPU_prototype-745cff?style=for-the-badge)
![CPU](https://img.shields.io/badge/PowerPC-64_bit-00a998?style=for-the-badge)

</div>

## Первый запуск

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
| PPU | 32 регистра, PC, LR, addi, addis, ori, lwz, stw, b |
| Память | Big-endian, проверка границ при чтении и записи слова |
| Диагностика | Ошибки при неизвестной инструкции и невыровненном PC |

## Планы

1. Расширить тесты PPU и добавить условные переходы.
2. Загрузить собственный тестовый ELF64 и реализовать минимальные вызовы LV2.
3. Добавить SPU и вывод первого кадра через RSX/Vulkan.
4. Проверить God of War III и Grand Theft Auto V на воспроизводимых сценах.

Игры пока не запускаются. Первая цель — 30 FPS при 720p, следующая — 60 FPS
с сохранением скорости игры. Измерений пока нет.

Исходный код написан для NOVA. Проект не связан с Sony или командой RPCS3.
Игры, прошивка и ключи в репозиторий не входят.
