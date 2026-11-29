# Handoff: testador

Atualizado: 2026-11-29 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: `EDEN_REPORT_VERSION_READ=1` (`critical-path-study.md` 10.92)
- Build do `dev` com o experimento. Ocarina embaixo da sacada: `medio` contra `medio EDEN_REPORT_VERSION_READ=1`
  (variáveis separadas por espaço no perfil; o log diz `[RenderThread] EDEN_REPORT_VERSION_READ=1`), duas partidas por braço.
- Com a chave: `oot-flicker-sweep.json` e `oot-sign.json`, conferindo que não pisca. Relatar o segmento
  `report_version_read` da linha `Render thread` (diretas, esperas só do pacote e caídas no `exact` por motivo).
- Depois, `EDEN_UBO_KEEP_COMPUTE=1` (`critical-path-study.md` 10.93): Ocarina embaixo da sacada e FE na praça,
  `medio` contra `medio EDEN_UBO_KEEP_COMPUTE=1`, duas partidas por braço; com a chave, `oot-flicker-sweep.json` e
  `oot-sign.json` sem piscar. Relatar a linha `[UniformKeep] EDEN_UBO_KEEP_COMPUTE=1` (preservados, invalidados por
  motivo, cópias de UBO evitadas).

## 2. O que mandar de volta
- **Logs:** `.\vibeden.ps1 logs -Push` e o hash curto que ele imprimir.
- **Relato** no fim de `draw-path-plan.md`, no número seguinte ao último do `origin/dev`: tabela por braço com quadro,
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
