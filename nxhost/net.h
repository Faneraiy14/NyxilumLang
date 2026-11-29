/* nxhost/net.h - мережа nx-next (SELFHOST_ROADMAP.md, H3.2): TCP/TLS
 * (tcp*), HTTP-клієнт і сервер (http*, urlStatus), WebSocket (ws*).
 * Публічне для main.c; без системних заголовків (на Windows winsock2.h
 * не можна підключати після windows.h) - решта в net_int.h. */
#ifndef NXHOST_NET_H
#define NXHOST_NET_H

#include "../nyxvm/include/nyxvm.h"

/* tcpConnect, tcpSend, tcpReceive, tcpStartTls, tcpClose, httpGet,
 * httpPost, httpRequest, urlStatus, httpServer, wsConnect, wsSend,
 * wsReceive, wsClose. */
void nxh_register_net(NyxVM *vm);

/* Як готувати VM потоку wsHandler (у nx-next - register_all з main.c, той
 * самий, що й для spawn). Задано - wsHandler(ws, request) виконується, як у
 * C#, в окремому потоці на новій VM з копією глобальних; не задано - у
 * дочірньому процесі (fork, POSIX) або на місці (Windows). Викликати один
 * раз до запуску скрипта. */
void nxh_net_set_worker_init(void (*init)(NyxVM *vm));

#endif
