nyxilum-engine-mcp

MCP-сервер, що дає AI-асистенту запускати NyxilumEngine (Docker-образ із nx і рушієм).

(Перший абзац «що це» дописано 2026-11-25, щоб README одразу казав, що за проєкт; далі — як було, без змін.)

06.10.2026 (fe14149) - LICENSE (MIT) додано (package.json казав MIT, файлу не
було). Dockerfile: node:22-bookworm-slim + nx v1.8.3 + libicu72 (run.js
передає nx лише білий список env, тож без ICU nx падає) + клон публічного
NyxilumEngine у /opt/NyxilumEngine (ARG ENGINE_REF, типово main;
NYXILUM_ENGINE_ROOT). Перевірено в контейнері: tools/list = 2, engine_run
tests/headless_logic_test.nx -> "УСІ ПЕРЕВІРКИ ПРОЙШЛИ". README - розділ
Docker. CI в репо немає.