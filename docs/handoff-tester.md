# Handoff: testador

Atualizado: 2026-11-27 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: A/B do E2-2 (`critical-path-study.md` 10.45; linha do E2-2 em `windows-pending.md`)
- Você roda só quando o usuário não está no PC, e sem admin: **perfil de CPU e ETL do kernel ficam com o usuário.**
- Build do `dev` no commit desta linha ou depois, `Release`. Ocarina embaixo da sacada e FE na praça (`fe_arm.py`), `medio`,
  três braços na mesma sessão: `off`, `EDEN_POLICY=e2_samples_budget=e2-2` e
  `EDEN_POLICY=e2_samples_budget=e2-2,e2_draw_path=e2-1-state` e, por último, o E2-3:
  `EDEN_POLICY=e2_samples_budget=e2-2,e2_buffer_handoff=on` (10.51; se cair ou der erro de validação, pare e mande o log); no FE, duas rodadas alternadas, como em 10.39.
- Por braço: quadro, `1% low`, `>40 ms/min`, `Threads:`, a linha `Render thread` (`E waited for R` por sítio,
  `samples_budget_refused`, o trecho `e2_samples_budget=`), `Cache locks` e a imagem a olho.
- **Pare e diga** se num braço com a sonda aparecer `other` diferente de 0 nos selos, dreno em pacote postado, a
  linha de divergência do bit do zpass, ou imagem errada (sombra, oclusão).
- Na mesma build, o D1 (linha do D1 em `windows-pending.md`): no Ocarina e no FE, com `native_read_back=trap-early-check`,
  um braço com `EDEN_D1_TICKFRAME_INVALIDATE=0` e outro com `=1`: `differ_reads`/`differ_bytes`, os contadores novos das
  linhas `Read back early` e `Read back wait` (`raced after check` deve dar 0) e a linha `[D1]`. E a linha
  `[SessionLifecycle]` (`refused_remaps=`, `violations=0`) de cada partida.
- **Mande:** os logs pelo `logs -Push`; o relato no rótulo 10.x livre seguinte do `origin/dev`, só o medido.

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
