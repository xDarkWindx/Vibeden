# Handoff: testador

Atualizado: 2026-11-27 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: `OCCL_LEAN`, `flush_clean_on_e` e o delta do EXP35 numa build (`critical-path-study.md` 10.63, 10.68; linhas em `windows-pending.md`)
- Você roda só quando o usuário não está no PC, e sem admin: **perfil de CPU e ETL do kernel ficam com o usuário.**
- Build do `dev` atual, `Release`, `medio`. Ocarina embaixo da sacada e FE na praça.
- **`OCCL_LEAN` primeiro:** uma partida `EDEN_POLICY=occl_lean=verify` em cada jogo: `differ` e `failed` devem dar 0 (se
  não, mande o log `[OcclLean]`). Depois `off` contra `occl_lean=on`, duas partidas por braço, alternadas. Ler a linha
  `Occlusion lean` (draws `lean`/s, médias do estágio 4, `drawn_lean`, `not_ready`) e `Threads:`. Imagem a olho em
  sombras, oclusão e profundidade.
- **`flush_clean_on_e`:** `off` contra `flush_clean_on_e=on`, duas partidas por braço no Ocarina e duas rodadas no FE;
  uma partida extra de cada jogo com `on` e `native_read_back=trap-early-check`. Ler `memory flush` em `E waited for R` e
  a linha `Flush clean on E` (`texture_r_behind` primeiro).
- **Delta do EXP35** (10.70): FE duas rodadas e Ocarina, `held_write_answer=mirror` vs `=collect-clean` vs
  `=collect-all`. Ler quadro, `slow writes/s` (`Guest callbacks by core`) e a linha `Held write collect`
  (`clean page memo hits/misses`, `clean pages GPU-modified when applied`, que deve dar 0).
- **Pare e diga** se a imagem errar, se o check achar diferença ou se houver queda.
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
