// app.js — сторінка пісочниці: редактор з підсвічуванням, приклади, запуск у Worker, зупинка,
// посилання з кодом (#code=...), збереження чернетки в localStorage.
'use strict';
(function () {
    const $ = (id) => document.getElementById(id);
    const code = $('code'), hl = $('highlight'), gutter = $('gutter'), out = $('output'), status = $('status');
    const runBtn = $('run'), stopBtn = $('stop'), shareBtn = $('share'), examples = $('examples'), stdin = $('stdin');
    const MAX_INSN = 2e9;             // ~20-30 с роботи; далі nyxvm зупиняє програму сама
    const MAX_MEM = 512 * 1024 * 1024;
    const MAX_OUT = 1 << 20;          // більше 1 МБ виводу не показуємо - вкладка не завмре
    const EX = window.NYX_EXAMPLES || [];

    // ---------- підсвічування ----------
    const KW = new Set('func extern var if else while for in return break continue struct self super import try catch throw extends state'.split(' '));
    const CONST = new Set(['true', 'false', 'null']);
    const TYPES = new Set('int int8 int16 int32 int64 uint8 uint16 uint32 uint64 float float32 float64 i32 i64 f32 f64 byte char bool string void ptr'.split(' '));
    const esc = (s) => s.replace(/[&<>]/g, (c) => (c === '&' ? '&amp;' : c === '<' ? '&lt;' : '&gt;'));
    const span = (cls, s) => '<span class="' + cls + '">' + esc(s) + '</span>';

    function highlight(src) {
        let html = '', i = 0;
        const n = src.length;
        while (i < n) {
            const ch = src[i];
            if (ch === '/' && src[i + 1] === '/') {
                let j = src.indexOf('\n', i); if (j < 0) j = n;
                html += span('c', src.slice(i, j)); i = j;
            } else if (ch === '/' && src[i + 1] === '*') {
                let j = src.indexOf('*/', i + 2); j = j < 0 ? n : j + 2;
                html += span('c', src.slice(i, j)); i = j;
            } else if (ch === '"') {
                // рядок з ${...}: вираз усередині підсвічується як код
                let j = i + 1, part = '"';
                while (j < n && src[j] !== '"' && src[j] !== '\n') {
                    if (src[j] === '\\' && j + 1 < n) { part += src[j] + src[j + 1]; j += 2; continue; }
                    if (src[j] === '$' && src[j + 1] === '{') {
                        let d = 1, k = j + 2;
                        while (k < n && d > 0 && src[k] !== '\n') { if (src[k] === '{') d++; else if (src[k] === '}') d--; k++; }
                        html += span('s', part) + span('k', '${') + highlight(src.slice(j + 2, d === 0 ? k - 1 : k)) + (d === 0 ? span('k', '}') : '');
                        part = ''; j = k; continue;
                    }
                    part += src[j]; j++;
                }
                if (src[j] === '"') { part += '"'; j++; }
                html += span('s', part); i = j;
            } else if (/[0-9]/.test(ch)) {
                const m = /^(0[xX][0-9A-Fa-f_]+|\d[\d_]*(\.\d+)?([eE][+-]?\d+)?)/.exec(src.slice(i, i + 64));
                html += span('n', m[0]); i += m[0].length;
            } else if (/[\p{L}_]/u.test(ch)) {
                const m = /^[\p{L}\p{N}_ʼ']*/u.exec(src.slice(i, i + 200));
                let w = m[0].replace(/['ʼ]+$/, '');
                if (!w) w = ch;
                const after = src.slice(i + w.length).match(/^\s*\(/);
                html += KW.has(w) ? span('k', w) : CONST.has(w) ? span('n', w) : TYPES.has(w) ? span('t', w)
                    : after ? span('f', w) : esc(w);
                i += w.length;
            } else {
                html += esc(ch); i++;
            }
        }
        return html;
    }

    let lastLines = 0;
    function render() {
        hl.innerHTML = highlight(code.value) + '\n';
        const lines = code.value.split('\n').length;
        if (lines !== lastLines) {
            lastLines = lines;
            gutter.textContent = Array.from({ length: lines }, (_, k) => k + 1).join('\n') + '\n';
        }
        syncScroll();
    }
    function syncScroll() {
        hl.scrollTop = code.scrollTop; hl.scrollLeft = code.scrollLeft; gutter.scrollTop = code.scrollTop;
    }

    // ---------- редагування: Tab, Enter з відступом ----------
    function insert(text) {
        code.setRangeText(text, code.selectionStart, code.selectionEnd, 'end');
        onEdit();
    }
    code.addEventListener('keydown', (e) => {
        if ((e.ctrlKey || e.metaKey) && e.key === 'Enter') { e.preventDefault(); run(); return; }
        if (e.key === 'Tab' && !e.ctrlKey && !e.altKey) {
            e.preventDefault();
            const s = code.selectionStart, v = code.value;
            const ls = v.lastIndexOf('\n', s - 1) + 1;
            if (e.shiftKey) {
                if (v.startsWith('    ', ls)) { code.setRangeText('', ls, ls + 4, 'preserve'); code.selectionStart = code.selectionEnd = Math.max(ls, s - 4); onEdit(); }
            } else insert('    ');
            return;
        }
        if (e.key === 'Enter' && !e.shiftKey) {
            e.preventDefault();
            const s = code.selectionStart, v = code.value;
            const ls = v.lastIndexOf('\n', s - 1) + 1;
            let ind = /^[ \t]*/.exec(v.slice(ls, s))[0];
            if (/\{\s*$/.test(v.slice(ls, s))) ind += '    ';
            insert('\n' + ind);
            return;
        }
        if (e.key === '}') {
            const s = code.selectionStart, v = code.value;
            const ls = v.lastIndexOf('\n', s - 1) + 1;
            if (/^ {4,}$/.test(v.slice(ls, s))) { e.preventDefault(); code.setRangeText('}', s - 4, s, 'end'); onEdit(); }
        }
    });
    let saveTimer = 0;
    function onEdit() {
        render();
        clearTimeout(saveTimer);
        saveTimer = setTimeout(() => { try { localStorage.setItem('nyx-playground-code', code.value); } catch (e) { /* приватний режим */ } }, 300);
    }
    code.addEventListener('input', onEdit);
    code.addEventListener('scroll', syncScroll);

    function goToLine(n) {
        const lines = code.value.split('\n');
        const line = Math.max(1, Math.min(n, lines.length));
        let off = 0;
        for (let k = 0; k < line - 1; k++) off += lines[k].length + 1;
        code.focus();
        code.setSelectionRange(off, off + lines[line - 1].length);
        const lh = parseFloat(getComputedStyle(code).lineHeight) || 21;
        code.scrollTop = Math.max(0, (line - 4) * lh);
        syncScroll();
    }

    // ---------- вивід ----------
    let outLen = 0, truncated = false;
    function clearOut() { out.textContent = ''; outLen = 0; truncated = false; }
    function appendOut(text, isErr) {
        if (truncated) return;
        if (outLen + text.length > MAX_OUT) {
            text = text.slice(0, MAX_OUT - outLen);
            truncated = true;
        }
        outLen += text.length;
        // «рядок N» і «на рядку N» у повідомленнях про помилку - посилання на рядок коду
        const err = isErr || /Runtime Error|Parse Error|Помилка/.test(text);
        const re = /(на рядку|рядок) (\d+)/g;
        let last = 0, m;
        const frag = document.createDocumentFragment();
        const plain = (s) => {
            if (!s) return;
            if (err) { const sp = document.createElement('span'); sp.className = 'err'; sp.textContent = s; frag.appendChild(sp); }
            else frag.appendChild(document.createTextNode(s));
        };
        while (err && (m = re.exec(text))) {
            plain(text.slice(last, m.index));
            const a = document.createElement('a');
            a.className = 'line'; a.textContent = m[0];
            const ln = parseInt(m[2], 10);
            a.addEventListener('click', () => goToLine(ln));
            frag.appendChild(a);
            last = m.index + m[0].length;
        }
        plain(text.slice(last));
        if (truncated) {
            const sp = document.createElement('span');
            sp.className = 'err';
            sp.textContent = '\n… вивід обрізано (понад 1 МБ)\n';
            frag.appendChild(sp);
        }
        out.appendChild(frag);
        out.scrollTop = out.scrollHeight;
    }

    // ---------- Worker ----------
    let worker = null, ready = false, runId = 0, running = false, pending = null;
    function startWorker() {
        ready = false;
        worker = new Worker('worker.js');
        worker.onmessage = (ev) => {
            const m = ev.data;
            if (m.type === 'ready') {
                ready = true;
                if (!running) status.textContent = 'готово';
                if (pending) { const p = pending; pending = null; worker.postMessage(p); }
            } else if (m.type === 'fatal') {
                status.textContent = 'не вдалося завантажити nyxvm.wasm';
                appendOut('Не вдалося завантажити nyxvm.wasm: ' + m.message + '\n' +
                    'Сторінку треба відкривати через веб-сервер (не file://), а nyxvm.wasm має лежати поруч (playground/build.sh).\n', true);
                setRunning(false);
            } else if (m.id === runId) {
                if (m.type === 'out') appendOut(m.text, m.fd === 2);
                else if (m.type === 'done') {
                    setRunning(false);
                    status.textContent = (m.code === 0 ? 'виконано' : m.code === 3 ? 'зупинено: забагато кроків або пам\'яті'
                        : m.code === 1 ? 'помилка' : 'exit(' + m.code + ')') + ' · ' + m.ms + ' мс';
                }
            }
        };
        worker.onerror = (e) => { status.textContent = 'помилка Worker'; appendOut(String(e.message || e) + '\n', true); setRunning(false); };
    }
    function setRunning(on) {
        running = on;
        runBtn.disabled = on;
        stopBtn.disabled = !on;
    }
    function run() {
        if (running) return;
        clearOut();
        setRunning(true);
        status.textContent = 'виконується…';
        const msg = { type: 'run', id: ++runId, code: code.value, stdin: stdin.value + (stdin.value && !stdin.value.endsWith('\n') ? '\n' : ''), maxInstructions: MAX_INSN, maxMemory: MAX_MEM };
        if (ready) worker.postMessage(msg); else pending = msg;
    }
    function stop() {
        if (!running) return;
        worker.terminate();
        runId++;
        setRunning(false);
        appendOut('\n■ зупинено\n', true);
        status.textContent = 'зупинено';
        startWorker();
    }
    runBtn.addEventListener('click', run);
    stopBtn.addEventListener('click', stop);

    // ---------- приклади ----------
    EX.forEach((e, k) => {
        const o = document.createElement('option');
        o.value = String(k); o.textContent = e.title;
        examples.appendChild(o);
    });
    function loadExample(k) {
        const e = EX[k];
        if (!e) return;
        code.value = e.code;
        stdin.value = e.stdin || '';
        $('stdin-box').open = !!e.stdin;
        code.scrollTop = 0;
        onEdit();
    }
    examples.addEventListener('change', () => { loadExample(+examples.value); examples.value = ''; code.focus(); });

    // ---------- посилання з кодом ----------
    const b64 = (u8) => { let s = ''; for (const b of u8) s += String.fromCharCode(b); return btoa(s).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, ''); };
    const unb64 = (s) => { const t = atob(s.replace(/-/g, '+').replace(/_/g, '/')); return Uint8Array.from(t, (c) => c.charCodeAt(0)); };
    async function pipe(u8, stream) { return new Uint8Array(await new Response(new Blob([u8]).stream().pipeThrough(stream)).arrayBuffer()); }
    async function encodeCode(text) {
        const raw = new TextEncoder().encode(text);
        if (typeof CompressionStream === 'function') {
            try { return 'z' + b64(await pipe(raw, new CompressionStream('deflate-raw'))); } catch (e) { /* старий браузер */ }
        }
        return 'p' + b64(raw);
    }
    async function decodeCode(s) {
        const kind = s[0], data = unb64(s.slice(1));
        if (kind === 'z') return new TextDecoder().decode(await pipe(data, new DecompressionStream('deflate-raw')));
        if (kind === 'p') return new TextDecoder().decode(data);
        throw new Error('невідомий формат');
    }
    shareBtn.addEventListener('click', async () => {
        const hash = '#code=' + await encodeCode(code.value);
        try { history.replaceState(null, '', hash); } catch (e) { location.hash = hash; }
        try {
            await navigator.clipboard.writeText(location.href);
            status.textContent = 'посилання скопійовано';
        } catch (e) {
            status.textContent = 'посилання - в адресному рядку';
        }
    });

    // ---------- старт ----------
    async function init() {
        let text = null;
        const m = /#code=([A-Za-z0-9_-]+)/.exec(location.hash);
        if (m) { try { text = await decodeCode(m[1]); } catch (e) { appendOut('Не вдалося прочитати код з посилання.\n', true); } }
        if (text === null) { try { text = localStorage.getItem('nyx-playground-code'); } catch (e) { /* */ } }
        if (text === null || text === '') loadExample(0);
        else { code.value = text; onEdit(); }
        startWorker();
    }
    init();
})();
