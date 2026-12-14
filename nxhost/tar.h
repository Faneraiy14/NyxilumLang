/* nxhost/tar.h - tar і tar.gz для nx-next: tarExtract, tarEntries (як у C#,
 * Runtime/Modules/TarExtractor.cs). Розпакування gzip - власне (deflate.c). */
#ifndef NXHOST_TAR_H
#define NXHOST_TAR_H

#include "../nyxvm/include/nyxvm.h"

void nxh_register_tar(NyxVM *vm);

#endif
