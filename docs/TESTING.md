# Проверки и ограничения

## Уже выполнено для соответствующего IMG

- В QEMU с 64, 128 и 256 MiB команда `mem` показала соответственно 63, 127
  и 255 MiB доступной RAM.
- В QEMU проверены `shutdown`, кнопка выключения в меню и `reboot`; при
  отключённом ACPI проверено сообщение об ошибке в консоли.
- Проверены USB xHCI мышь и клавиатура напрямую и через USB 2-хаб, движение,
  нажатие кнопки и Super+T; проверены основной Enter и Enter цифрового блока.
- Проверены загрузка через MBR и цепочка через VBR; отдельно проверена загрузка
  тестового ISO. Это тесты виртуальной машины, не подтверждение реального BIOS.
- На хосте выполнялись тесты путей/файлов, E820 и ограниченного разбора AML
  с AddressSanitizer и UndefinedBehaviorSanitizer; для `_S5_` также проверены
  некорректные и 200000 случайных входов.
- Повторная сборка из этого дерева дала IMG, побайтно совпадающий по SHA-256
  с `LumoOS-System-Power-CD-Test.img` в использованной среде.

## Повторение локальных тестов

Из корня исходников на Linux с GCC:

```sh
gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g \
  tools/check_lunsole.c kernel/fs.c kernel/clipboard.c drivers/pci.c \
  -o /tmp/lumo-check-lunsole
/tmp/lumo-check-lunsole

gcc -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g \
  tools/check_bios_memory.c -o /tmp/lumo-check-memory
/tmp/lumo-check-memory

gcc -std=c11 -Wall -Wextra -Wno-unused-function -Werror \
  -fsanitize=address,undefined -g tools/check_power_parser.c \
  -o /tmp/lumo-check-power
/tmp/lumo-check-power
```

`python3 tools/check_boot256.py` проверяет текущую геометрию 320 секторов,
несмотря на историческое имя файла. Некоторые старые тесты в `tools/` относятся
к прежним версиям. Скрипты QEMU с GDB читают символы `kernel.elf` и иногда
`xhci_lab.elf`: они должны быть собраны из **того же исходного дерева и с теми
же настройками**, что проверяемый IMG. `build-qemu.sh` удаляет свои временные
ELF, поэтому для таких ручных тестов их необходимо собрать отдельно, см.
`docs/BUILD.md`.

## Проверка на Irbis

Новая сборка ещё не подтверждена на Irbis NB287. Сохраните известный рабочий
образ и важные данные. В подходящем BIOS/Legacy-режиме проверьте загрузку,
мышь, `mem`, `cd`, выключение из меню, `shutdown` и `reboot`. Сначала не
создавайте важных данных в RAM-диске. Если питание не выключилось, устройство
остаётся включённым даже после сообщения об ошибке; для выключения используйте
штатную кнопку питания компьютера.

Нет гарантии корректной работы с любыми контроллерами USB, ACPI-таблицами,
дисками или прошивками. Нет UEFI/Secure Boot, USB persistence, полноценного
управления памятью и подтверждённой поддержки Wi-Fi. Сеть и HTTPS остаются
экспериментальными.
