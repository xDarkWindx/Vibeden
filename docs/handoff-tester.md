# Handoff: testador

Atualizado: 2026-11-25 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: lado de buffers do draw (`draw-path-plan.md` 32.207; linha em `windows-pending.md`)
- `git fetch origin dev`, `git merge --ff-only`, build `all`; `BuildType` `Release` no `.info`.
- **Ocarina embaixo da sacada, pela rota, alternadas:** `medio base-nova`, `medio base-nova gsn`, `medio base-nova upm`,
  e de novo as três; depois uma de cada conferência: `medio base-nova gsv`, `medio base-nova upmv`, `medio base-nova dhs`.
- Relatar: quadro, `1% low`, `>40 ms/min`; as linhas `Grouped storage` e `Uniform page memo` (pulados ou guardados,
  motivos, diferenças 0 nos `verify`); em `Native storage bindings`, `storage resolution hits` no `gsn`; no `dhs`, a linha
  `Draw hand-off` (diferenças e as da captura), para comparar com as 31 do `dhv` de 32.195; imagem a olho.
- **Travamento ao fechar (32.210, corrigido no `dev`):** conte os fechamentos limpos com `base-nova` (meta: 30, metade
  pelo `quit` e metade pelo menu) e confira em cada log o `[Health]` depois do `quit`; num travamento, guarde log e dump
  e copie as linhas `[SyncOps]`/`[ReadBack] ... has waited`. Dump de build antigo: compilar o commit no `Pai` para ter o PDB.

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
