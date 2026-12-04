/* nxhost/db.h - вбудована база NyxilumDb для nx-next: dbOpen, dbClose, dbSet,
 * dbGet, dbHas, dbDelete, dbKeys, dbCount, dbCheckpoint (як у C#,
 * VirtualMachine.cs). Формат файлів - той самий, що в C#-бібліотеці
 * NyxilumDb: базу, записану C#-nx, відкриває nx-next, і навпаки. */
#ifndef NXHOST_DB_H
#define NXHOST_DB_H

#include "../nyxvm/include/nyxvm.h"

void nxh_register_db(NyxVM *vm);

#endif
