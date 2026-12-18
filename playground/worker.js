// worker.js — виконує програму в окремому потоці, щоб сторінка не завмирала; «Зупинити» просто
// завершує цей Worker. Повідомлення: {type:'run', id, code, stdin, maxInstructions, maxMemory} ->
// {type:'out', id, text, fd}... {type:'done', id, code, ms} | {type:'ready'} | {type:'fatal', message}
'use strict';
importScripts('wasi.js');

const modulePromise = (async () => {
    const url = 'nyxvm.wasm';
    if (WebAssembly.compileStreaming) {
        try { return await WebAssembly.compileStreaming(fetch(url)); } catch (e) { /* сервер без application/wasm */ }
    }
    const r = await fetch(url);
    if (!r.ok) throw new Error('nyxvm.wasm: ' + r.status);
    return WebAssembly.compile(await r.arrayBuffer());
})();

modulePromise.then(() => self.postMessage({ type: 'ready' }),
    (e) => self.postMessage({ type: 'fatal', message: String(e && e.message || e) }));

self.onmessage = async (ev) => {
    const msg = ev.data;
    if (msg.type !== 'run') return;
    let mod;
    try { mod = await modulePromise; } catch (e) { return; }
    const t0 = performance.now();
    // вивід збирається шматками й відправляється не частіше ніж раз на 30 мс
    let buf = '', fdBuf = 1, last = 0;
    const flush = () => { if (buf) { self.postMessage({ type: 'out', id: msg.id, text: buf, fd: fdBuf }); buf = ''; } last = performance.now(); };
    const r = await self.NyxWasi.runNyx(mod, msg.code, {
        stdin: msg.stdin,
        maxInstructions: msg.maxInstructions,
        maxMemory: msg.maxMemory,
        onOutput(text, fd) {
            if (fd !== fdBuf) flush();
            fdBuf = fd;
            buf += text;
            if (buf.length > 65536 || performance.now() - last > 30) flush();
        },
    });
    flush();
    self.postMessage({ type: 'done', id: msg.id, code: r.code, ms: Math.round(performance.now() - t0) });
};
