// wasi.js — найменший шар WASI для nyxvm.wasm: stdout/stderr у функцію, stdin з рядка, годинник.
// Файлової системи, змінних оточення й мережі немає: програма в пісочниці бачить лише вшиту
// стандартну бібліотеку. Працює і в браузері (Web Worker, importScripts), і в node (require).
'use strict';
(function (root) {
    const ESUCCESS = 0, EBADF = 8, ESPIPE = 70, ENOTCAPABLE = 76, ENOSYS = 52;

    class NxExit extends Error {
        constructor(code) { super('exit ' + code); this.code = code; }
    }

    // Запускає один текст програми у свіжому екземплярі модуля (чиста пам'ять щоразу).
    // opts: {stdin: рядок, onOutput(text, fd), maxInstructions, maxMemory}
    // Повертає {code}: 0 - гаразд, 1 - помилка (текст уже в onOutput), 3 - обмеження, інше - exit(n).
    async function runNyx(module, source, opts) {
        const enc = new TextEncoder();
        const stdin = enc.encode(opts.stdin || '');
        let stdinPos = 0;
        const decoders = { 1: new TextDecoder(), 2: new TextDecoder() };
        let mem = null;
        const view = () => new DataView(mem.buffer);
        const bytes = () => new Uint8Array(mem.buffer);
        const now = () => (typeof performance !== 'undefined' ? performance.now() : Date.now());

        const wasi = {
            environ_sizes_get(countPtr, sizePtr) { view().setUint32(countPtr, 0, true); view().setUint32(sizePtr, 0, true); return ESUCCESS; },
            environ_get() { return ESUCCESS; },
            clock_time_get(id, _precision, outPtr) {
                const ns = id === 0 ? BigInt(Date.now()) * 1000000n : BigInt(Math.round(now() * 1e6));
                view().setBigUint64(outPtr, ns, true);
                return ESUCCESS;
            },
            fd_close(fd) { return fd <= 2 ? ESUCCESS : EBADF; },
            fd_fdstat_get(fd, ptr) {
                if (fd > 2) return EBADF;
                const v = view();
                v.setUint8(ptr, 2);              // символьний пристрій: stdout буферизується по рядках
                v.setUint16(ptr + 2, 0, true);
                v.setBigUint64(ptr + 8, 0xffffffffn, true);
                v.setBigUint64(ptr + 16, 0xffffffffn, true);
                return ESUCCESS;
            },
            fd_fdstat_set_flags(fd) { return fd <= 2 ? ESUCCESS : EBADF; },
            fd_prestat_get() { return EBADF; },  // жодної відкритої теки
            fd_prestat_dir_name() { return EBADF; },
            fd_seek(fd) { return fd <= 2 ? ESPIPE : EBADF; },
            fd_read(fd, iovs, iovsLen, nreadPtr) {
                if (fd !== 0) return EBADF;
                const v = view(), b = bytes();
                let n = 0;
                for (let i = 0; i < iovsLen; i++) {
                    const p = v.getUint32(iovs + i * 8, true), len = v.getUint32(iovs + i * 8 + 4, true);
                    const k = Math.min(len, stdin.length - stdinPos);
                    b.set(stdin.subarray(stdinPos, stdinPos + k), p);
                    stdinPos += k;
                    n += k;
                    if (k < len) break;
                }
                v.setUint32(nreadPtr, n, true);
                return ESUCCESS;
            },
            fd_write(fd, iovs, iovsLen, nwrittenPtr) {
                if (fd !== 1 && fd !== 2) return EBADF;
                const v = view(), b = bytes();
                let n = 0;
                for (let i = 0; i < iovsLen; i++) {
                    const p = v.getUint32(iovs + i * 8, true), len = v.getUint32(iovs + i * 8 + 4, true);
                    const text = decoders[fd].decode(b.subarray(p, p + len), { stream: true });
                    if (text) opts.onOutput(text, fd);
                    n += len;
                }
                v.setUint32(nwrittenPtr, n, true);
                return ESUCCESS;
            },
            path_open() { return ENOTCAPABLE; },
            path_remove_directory() { return ENOTCAPABLE; },
            path_unlink_file() { return ENOTCAPABLE; },
            proc_exit(code) { throw new NxExit(code); },
        };
        // будь-який інший виклик WASI, якщо новіша збірка його попросить, - «не підтримується»
        const imports = { wasi_snapshot_preview1: new Proxy(wasi, { get: (t, k) => t[k] || (() => ENOSYS) }) };

        const inst = await WebAssembly.instantiate(module, imports);
        const ex = inst.exports;
        mem = ex.memory;
        ex._initialize();
        const src = enc.encode(source);
        const p = ex.nxp_alloc(src.length);
        bytes().set(src, p);
        let code;
        try {
            code = ex.nxp_run(p, src.length, opts.maxInstructions || 0, opts.maxMemory || 0);
        } catch (e) {
            if (e instanceof NxExit) code = e.code;
            else {
                // переповнення стеку wasm, нестача пам'яті тощо - пастка, а не помилка мови
                opts.onOutput('Runtime Error: ' + (e && e.message ? e.message : String(e)) + '\n', 2);
                code = 1;
            }
        }
        for (const fd of [1, 2]) { const t = decoders[fd].decode(); if (t) opts.onOutput(t, fd); }
        return { code };
    }

    const api = { runNyx };
    if (root) root.NyxWasi = api;
    if (typeof module === 'object' && module && module.exports) module.exports = api;
})(typeof self !== 'undefined' ? self : this);
