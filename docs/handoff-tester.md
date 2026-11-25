# Handoff: testador

Atualizado: 2026-11-25 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: rodada de promoção da base nova (`draw-path-plan.md` 32.190; linha em `windows-pending.md`)
- A limpeza dos descartados já entrou (`draw-path-plan.md` 32.191): `git fetch origin dev`, `git merge --ff-only`, build
  `all`, `BuildType` `Release` no `.info`. Os perfis `dlv`, `dlvq`, `rfb`, `rfp`, `ldo`, `ldr`, `bal`, `nrto` não existem mais.
- **Ocarina embaixo da sacada** (`measurement.md`): **duas partidas por braço, alternadas**: `medio combo-sl qmdi`,
  `medio pin combo ind sl134 qmdi idle nrte`, `medio combo-sl qmdi`, `medio pin combo ind sl134 qmdi idle nrte`.
- **Mais duas no Ocarina, na mesma sessão** (`draw-path-plan.md` 32.193): `medio pin combo ind sl134 qmdi idle nrte dhl` e
  `medio ... nrte dhv`; no `dhv`, a linha `Draw hand-off` tem de mostrar 0 diferenças.
- **Outros jogos, uma partida por braço** (mesmos dois perfis, `medio`): FE na praça, Bananza na caverna, Pokopia
  (pontos de medida em `measurement.md`). Roteiro como dado só existe para o Ocarina: nos outros, monte o seu com
  `input_sequence` e `screenshot`, e o que funcionar vai para `tools/debug-server/routes/` num commit próprio.
- Por partida: `.\vibeden.ps1 run -Profile "<perfil>" -Game "<caminho>" -DebugServer` em segundo plano; o roteiro;
  `quit` (o erro de sonda do 4.7 está corrigido); `CloseMainWindow()`.
- **Imagem:** compare a olho o `screenshot` da cena entre os dois braços de cada jogo; diferença vira print no relato.
- **Uma captura de CPU do braço `nrte` no Ocarina** (Concurrency Visualizer ou o ETL do kernel, ~2 s na cena), convertida
  no PC com `tools/diagsession-json` e o PDB deste build (`measurement.md`); o `.json` vai com os logs. Serve ao 32.192.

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
