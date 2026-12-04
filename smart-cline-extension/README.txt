ПРОЄКТ: smart-cline-extension

ОПИС
VS Code розширення "Svyat Agent" — AI-агент для написання/редагування коду у стилі Roo Cline/Continue, але спеціально спроєктований під слабке залізо і повільні маленькі локальні моделі (наприклад Qwen2.5-Coder 0.5B через Ollama). Агент бачить файли проєкту, може їх читати/писати й виконувати команди в терміналі через простий текстовий tool-протокол, який сам парсить з відповіді моделі.

ТЕХ-СТЕК
- TypeScript, компілюється через tsc у CommonJS/ES2022, VS Code Extension API (engines.vscode ^1.85.0)
- Webview (media/main.js, style.css) для UI чату
- Працює з Ollama /api/generate або будь-яким OpenAI-сумісним локальним сервером (LM Studio, llama.cpp server, vLLM)
- Пакується як .vsix через @vscode/vsce

АРХІТЕКТУРА
- src/extension.ts — точка входу, реєстрація команд і webview-панелі
- src/chatPanel.ts — логіка чату й агентного циклу (модель думає -> викликає інструмент -> думає далі)
- src/llmClient.ts — стрімінг відповіді моделі і логіка "розумного" таймауту: connectTimeoutMs (очікування першої відповіді, поки модель вантажиться в пам'ять), stallTimeoutMs (скидається щоразу при новому токені — з'єднання живе, поки модель хоч щось генерує), опційний hardCapMs (абсолютна стеля)
- src/tools.ts — набір інструментів агента: read_file, list_dir, write_file, run_command; парсить виклики інструментів з тексту відповіді моделі через regex `<tool name="...">{json}</tool>`; write_file і run_command за замовчуванням питають підтвердження користувача (можна автозатвердити через налаштування)
- Ключові налаштування (svyatAgent.*): timeout.stallTimeoutMs, performance.numCtx, performance.maxHistoryMessages, llm.model, llm.apiUrl, agent.autoApproveFileEdits, agent.autoApproveTerminalCommands
- Режим "weakHardwareMode" — тримає малий контекст і коротку історію чату, щоб не заганяти слабку модель у своп

ВИПРАВЛЕНІ ПРОБЛЕМИ (були знайдені й полагоджені в межах ревізії, коміт 5b638c0, 28.08.2026)
- Збірка (npm run compile) була зламана через закомічену теку smart-cline-extension_passive/ (інше, не пов'язане розширення), яку tsc підхоплював разом з основним src/. Виправлено додаванням "smart-cline-extension_passive" в tsconfig.json exclude — `npm run compile` тепер завершується успішно (код 0) і збирає лише реальне розширення.
- Path-traversal у resolveWorkspacePath (src/tools.ts) — функція будувала шлях через vscode.Uri.joinPath без перевірки, що результат лишається всередині робочої папки, тож "../../.ssh/id_rsa" (від моделі напряму або через prompt injection з вмісту прочитаного файлу) читався/писався б будь-де на диску (read_file/list_dir взагалі без підтвердження, write_file — без підтвердження при увімкненому autoApproveFileEdits). Виправлено: обидва шляхи резолвляться через path.resolve() і звіряються, що joined === root або строго під root + path.sep.
