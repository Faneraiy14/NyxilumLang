#!/bin/bash
# Перехресний тест sys/tar (системний режим x86-64) проти C#-nx, nx-next/nxhost-nx і системного tar:
# ті самі архіви (tar, tar.gz, зловмисні), що й у tests/nxhost/tar_cross.sh, але з третім виконавцем -
# програмою tests/systems/tar/tar_read.nx, зібраною nxc. Вивід, дерево, права й відхилення мають
# збігатися в усіх трьох. TAR_BIG=1 - ще замір на великому tar.gz.
# Запуск: bash tests/systems/tar_sys_cross.sh   (NX=... - C#-nx; NX_NEXT=... - nx-next; без C#-nx сторона cs - теж nx-next)
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export TAR_SY=1
exec bash "$HERE/../nxhost/tar_cross.sh"
