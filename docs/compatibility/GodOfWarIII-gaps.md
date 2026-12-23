# God of War III: оценка пробелов совместимости

Срез исходников: `ae185777af4751e4ce324349b2985e420a540db3`.
В рамках этой оценки игра **не запускалась**; её текущая точка остановки,
необходимые ей функции и FPS неизвестны. В
[COMPATIBILITY.md](../../COMPATIBILITY.md) исторически отмечен экран копирайта;
[запись BCES00510 v01.00](../../database/compatibility/games.json) сохраняет
`early_ppu_startup`, `test_run: null` и `gameplay_fps: null`. Это не результат
текущего запуска. [IMPLEMENTATION_STATUS.md](../../IMPLEMENTATION_STATUS.md) и
[MISSING_FEATURES.md](../../MISSING_FEATURES.md) описывают исторический срез
`54b356c`, а не состояние текущего дерева.

Ниже — приоритеты проверки **потенциальных рисков**, а не установленные
требования игры или причины её остановки:

1. **Модули, импорты и старт PPU.** Сейчас
   [cellSysmodule](../../src/hle/system/cellSysmodule.cpp) отклоняет
   нереализованные модули, а
   [HybridModuleManager](../../src/lle/HybridModuleManager.cpp) сообщает о
   неразрешённом импорте, если нет гостевого экспорта или HLE-обработчика.
   [Интерпретатор PPU](../../src/cpu/ppu/interpreter/PPUInterpreter.cpp)
   также отклоняет неподдерживаемые инструкции. Расширять покрытие по
   воспроизводимым открытым ELF и тестам и отдельно проверять фактически
   вызванные импорты: статический список не является трассой выполнения.
2. **SPU, MFC и SPURS.** [SPU-интерпретатор](../../src/spu/interpreter/SPUInterpreter.cpp)
   и [каналы MFC](../../src/spu/channels/MFCChannels.cpp) отклоняют
   неподдерживаемые инструкции, каналы и команды;
   [SPURS](../../src/hle/threading/cellSpursExecution.cpp) ограничивает
   поддерживаемые варианты сервисов. Добавлять открытые тесты исполнения,
   DMA, синхронизации и планирования, прежде чем считать этот путь совместимым.
3. **RSX.** [FIFO](../../src/rsx/fifo/FIFOParser.hpp),
   [состояние рисования](../../src/rsx/commands/DrawCommands.cpp),
   [форматы вершин](../../src/rsx/geometry/VertexDecoder.cpp) и трансляторы
   [vertex](../../src/rsx/shaders/vertex/VertexProgramTranslator.cpp) /
   [fragment](../../src/rsx/shaders/fragment/FragmentProgramTranslator.cpp)
   явно отклоняют некоторые варианты. Проверять команды, форматы и шейдеры
   отдельными открытыми тестами с проверяемым изображением.
4. **Медиа, ввод и системные вызовы.** Проверять кодеки, аудио, ввод,
   файловую систему и потоки независимыми от игры тестами; например,
   [syscall dispatcher](../../src/syscalls/SyscallDispatcher.cpp) отклоняет
   неподдерживаемые вызовы. Такие ограничения — риск, но их использование
   конкретным титулом здесь не подтверждено.
5. **Производительность.** Оптимизировать по профилю только после
   подтверждения реальной управляемой сцены; синтетические показатели не
   являются игровым FPS и не подтверждают стабильные 30 FPS.

Открытые тесты, например [искусственный загрузочный диск](../../tests/integration/TestGameBoot.cpp),
[SPURS с созданным в тесте ELF](../../tests/integration/TestSpursExecution.cpp)
и [RSX FIFO](../../tests/unit/rsx/TestFIFO.cpp), проверяют отдельные пути,
а не этот коммерческий титул.
[Публичный индекс IBM Cell SDK](https://public.dhe.ibm.com/linux/cellsdk/docs/)
содержит архитектуру Cell BE, документацию PowerPC и SPU ISA; архитектура
разделяет PPE и SPE с локальной памятью SPU и передачами через MFC. Эти
материалы полезны для проверки модели, но не доказывают потребности игры.
