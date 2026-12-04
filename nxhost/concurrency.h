/* nxhost/concurrency.h - spawn/workerJoin і канали (H3.2), concurrency.c. */
#ifndef NXHOST_CONCURRENCY_H
#define NXHOST_CONCURRENCY_H

#include "../nyxvm/include/nyxvm.h"

/* spawn, workerJoin, newChannel, channelSend, channelReceive. */
void nxh_register_concurrency(NyxVM *vm);

/* Як готувати VM воркера перед завантаженням програми: ті самі функції
 * господаря, що в головної VM (у nx-next - register_all з main.c, разом з
 * nxh_register_concurrency - для вкладеного spawn). Не задано - лише
 * nxh_register_concurrency. Викликати один раз до першого запуску. */
void nxh_concurrency_set_worker_init(void (*init)(NyxVM *vm));

#endif
