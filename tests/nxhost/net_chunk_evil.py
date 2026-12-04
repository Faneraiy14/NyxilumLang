# Розмір chunk з переповненням (аудит 2.3, 02.12.2026): раніше крах і nx-, і C-сервера/клієнта.
#   srv ПОРТ - клієнт шле такі запити на httpServer; cli ПОРТ - зловмисний сервер для httpGet
import socket,sys,time,threading
mode,port=sys.argv[1],int(sys.argv[2])
if mode=="srv":   # клієнт до nx-сервера
    for size in [b"7fffffffffffffff",b"ffffffffffffffff",b"7ffffffffffffffe",b"5"]:
        s=socket.create_connection(("127.0.0.1",port)); s.settimeout(5)
        s.sendall(b"POST /body HTTP/1.1\r\nHost: localhost\r\nTransfer-Encoding: chunked\r\n\r\n"+size+b"\r\nAAAAA\r\n0\r\n\r\n")
        try: print(size.decode(), s.recv(200).split(b"\r\n")[0].decode())
        except Exception as e: print(size.decode(), "ERR", e)
        s.close()
else:  # зловмисний сервер для клієнта
    l=socket.socket(); l.setsockopt(socket.SOL_SOCKET,socket.SO_REUSEADDR,1); l.bind(("127.0.0.1",port)); l.listen(5)
    for size in [b"7fffffffffffffff",b"ffffffffffffffff"]:
        c,_=l.accept(); c.recv(4096)
        c.sendall(b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n"+size+b"\r\nAAAA\r\n0\r\n\r\n"); time.sleep(0.3); c.close()
