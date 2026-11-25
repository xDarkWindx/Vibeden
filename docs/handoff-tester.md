# Handoff: testador

Atualizado: 2026-11-25 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: rodada das baixas adiantadas (`draw-path-plan.md` 32.188; linha em `windows-pending.md`)
- `git fetch origin dev` e `git merge --ff-only`; build `all` em `77d58af1` ou depois; `BuildType` `Release` no `.info`.
- Ocarina **embaixo da sacada** (`measurement.md`): o save começa ali, câmera fixa desde o load, nada a ajustar.
- **Uma `medio` por braço, na mesma sessão**, nesta ordem: (1) `medio combo-sl qmdi` (controle); (2) `medio pin combo
  ind sl134 qmdi idle nrta`; (3) `medio pin combo ind sl134 qmdi idle nrte`. Se o brilho de (3) quebrar: (4) `medio pin
  combo ind sl134 qmdi idle nrtec` (conta as diferenças).
- Por partida, com as ferramentas do DS-2 (`debug-server.md` 3 e 4; é a primeira rodada que as usa):
  1. `.\vibeden.ps1 run -Profile "<perfil>" -Game "<caminho do Ocarina>" -DebugServer`, em segundo plano;
  2. `python -I tools/debug-server/run_route.py tools/debug-server/routes/ocarina-under-balcony.json --out-dir <pasta>`
     (para no primeiro erro e diz `--from <n>` para retomar; o `quit` é o último passo);
  3. depois do `quit`, fechar a janela por `CloseMainWindow()`; o `run` salva log e relatório.
- Passo do roteiro que errar (contagem de quadros, tela inesperada): ajuste o `.json`, retome, e o número que funcionou
  vai num commit próprio `debug-server: ...`.

## 2. O que mandar de volta
- **Logs:** `.\vibeden.ps1 logs -Push` e o hash curto que ele imprimir.
- **Relato** no fim de `draw-path-plan.md`, no número seguinte ao último do `origin/dev`: tabela por braço com quadro,
  `1% low`, `>40 ms/min`, brilho (certo ou errado, a olho no `screenshot`), e as linhas `Read back early`,
  `Read back wait`, `Read back`, `Back thread waits: Finish`; janela de 30 s da cena (`perf_report --from/--to`).
  Só o medido e as ressalvas; leitura, no máximo como hipótese. Uma linha em `history/validation-log.md`.
- **Print:** só se o brilho quebrar, ou se o roteiro parar numa tela inesperada.
- O que faltou nas ferramentas vai para `debug-server.md`, como fez o DS-2.

## 3. Não faça
- Não edite `plan.md`, `handoff-planner.md`, `windows-pending.md`, `inbox/` nem código em `src/`; não tire a linha
  da rodada de `windows-pending.md` (o planejador a tira ao ler).
- Não compare em absoluto partida na sacada (até `52a8d3af`) com partida embaixo dela (desde `191f87a1`).
- Não rode partida sem `medio`; o usuário não quer prints sem necessidade.
- Antes do push: `python3 -I tools/docs-check/docs_check.py --check` e `--commits <base>..HEAD`, lendo a saída.
