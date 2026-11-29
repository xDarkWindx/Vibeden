# Handoff: testador

Atualizado: 2026-11-29 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: medida do Lote 2 dos forks (`critical-path-study.md` 10.88)
- Build do `dev` com o lote (`6b73ef2c` ou depois), `Release`, uma instância, perfil `medio`.
- Rotas `ocarina-under-balcony.json` e `fe-plaza.json`. Braços (perfil digitado): `medio` e `medio EDEN_SUBMIT_RP_HALF=1
  EDEN_PROTECT_UNLOCKED=1` (duas variáveis, separadas por espaço; a vírgula só junta valores dentro do `EDEN_POLICY`);
  duas partidas por braço, alternadas, no mesmo dia. O overlay mostra as chaves no painel da direita.
- **Na mesma build, o piscar:** uma partida `medio` com `oot-flicker-sweep.json` e uma com `oot-sign.json`, sem chave
  (`macro_query_reads=exact` é o padrão desde `fa74a7a9`): não pode piscar; quadro esperado ~38 ms embaixo da sacada e
  ~20 ms na placa (`critical-path-study.md` 10.83, 10.84).
- Conferir no log as duas linhas de anúncio no braço com chave; imagem a olho (se quebrar, print e pare).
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
