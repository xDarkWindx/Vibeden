# Handoff: testador

Atualizado: 2026-11-29 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: os experimentos das notas de patch (`d688da94`, `f617a0c6`, `20fb747b`; regra `AGENTS.md` 4.1)
- Build `Release` do `dev` em `343cab49` ou depois (confira no título). Cada chave desligada por padrão; ligada, escreve
  uma linha `(experiment)` no log: confira que saiu. Ocarina embaixo da sacada, `medio`, 60 s, na mesma sessão, nesta
  ordem (`Todas` = a lista inteira abaixo, cada chave como token separado no perfil):
  1. `medio` (controle) · 2. `Todas` · 3. controle · 4. conferência: `"medio; EDEN_EXACT_QUERY_FLUSH=verify;
     EDEN_NATIVE_GROUPED_STORAGE=check"` (conte `[ExactQueryFlush] VERIFY MISMATCH` e avisos `[GroupedStorage]`; não
     vale como medida de quadro).
  5. Uma de cada, sozinha: `EDEN_EXACT_QUERY_FLUSH=1`; `EDEN_EXACT_QUERY_FLUSH=1; EDEN_PAYLOAD_QUERY_NO_CATCHUP=1` (a
     segunda depende da primeira); `EDEN_RENDER_PERIODIC_FLUSH=1`; `EDEN_UBO_SKIP_CACHE_SIZE=0`;
     `EDEN_UBO_GPU_PAGE_FILTER=1`; `EDEN_GUARD_PAGE_CACHE=1`; `EDEN_CAPTURE_FAST=1`; `EDEN_SAMPLES_UNIFORM_ALIGN=1`;
     `EDEN_NATIVE_GROUPED_STORAGE=0`. 6. Controle no fim.
- FE na praça: controle, `Todas`, controle.
- Se `Todas` ganhar ≥ 1 ms e nenhuma sozinha, pode vir uma segunda rodada que acumula as chaves; o planejador manda.
- Em cada braço: quadro, `1% low`, `>40 ms/min`, linhas `Threads:` e `Back thread`. Imagem: o usuário já
  conferiu com todas juntas (2026-11-29); não olhe braço por braço. No controle, as linhas do E1 (`[SessionLifecycle] ... violations=0`, `refused_remaps=`, `null_accesses=`).
- **Mande:** `logs -Push`; relato numa subseção nova de `critical-path-study.md`, no rótulo 10.x livre do `origin/dev`,
  com uma tabela por braço. Sem leitura; uma linha no `validation-log.md`.

## 2. O que mandar de volta
- **Logs:** `.\vibeden.ps1 logs -Push` e o hash curto que ele imprimir.
- **Relato** (quando o item 1 não disser outro lugar) no fim de `draw-path-plan.md`, no número seguinte ao último do `origin/dev`: tabela por braço com quadro,
  `1% low`, `>40 ms/min`, brilho (certo ou errado, a olho no `screenshot`), e as linhas `Read back early`,
  `Read back wait`, `Read back`, `Back thread waits: Finish`; o ruído entre as duas partidas do Ocarina; janela de 30 s da cena (`perf_report --from/--to`).
  Só o medido e as ressalvas; leitura, no máximo como hipótese. Uma linha em `history/validation-log.md`.
- **Print:** só se o brilho quebrar, ou se o roteiro parar numa tela inesperada.
- O que faltou nas ferramentas vai para `debug-server.md`, como fez o DS-2.

## 3. Não faça
- Não edite `plan.md`, `handoff-planner.md`, `windows-pending.md`, `inbox/` nem código em `src/`; não tire a linha
  da rodada de `windows-pending.md` (o planejador a tira ao ler).
- Não compare em absoluto partida na sacada (até `52a8d3af`) com partida embaixo dela (desde `191f87a1`).
- Não rode partida sem `medio`; o usuário não quer prints sem necessidade.
- Antes do push: `python3 -I tools/docs-check/docs_check.py --check` e `--commits <base>..HEAD`, lendo a saída.
