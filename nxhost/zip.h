/* nxhost/zip.h - архіви ZIP для nx-next: zipCreate, zipEntries, zipExtract,
 * zipExtractEntry (як у C#, Runtime/Modules/ArchiveModule.cs поверх
 * System.IO.Compression). Стиснення й розпакування - власні (deflate.c). */
#ifndef NXHOST_ZIP_H
#define NXHOST_ZIP_H

#include "../nyxvm/include/nyxvm.h"

void nxh_register_zip(NyxVM *vm);

#endif
