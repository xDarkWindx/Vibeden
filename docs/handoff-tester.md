# Handoff: testador

Atualizado: 2026-11-29 · branch `dev` · quem é: o agente na máquina do usuário que roda as partidas pelo servidor de
depuração (`debug-server.md`), sem o usuário na frente. Mede e relata; não decide nem muda código (`AGENTS.md` 2).

## 1. Agora: o grupo das notas de patch (`critical-path-study.md` 10.108; regra `AGENTS.md` 4.1)
- Build `Release` do `dev` em `fb02184a` ou depois (a mesma da rodada de 10.106 serve). `medio`, cada chave como token
  separado; confira a linha `(experiment)` de cada chave ligada.
- **A** = `EDEN_EXACT_QUERY_FLUSH=1; EDEN_PAYLOAD_QUERY_NO_CATCHUP=1`.
  **B** = A mais `EDEN_SAMPLES_UNIFORM_ALIGN=1; EDEN_CAPTURE_FAST=1; EDEN_UBO_GPU_PAGE_FILTER=1`.
- Ocarina embaixo da sacada, 60 s parado: A, B, A, B, A, B (três pares alternados, sem instância empilhada: espere o
  `quit` fechar antes de abrir a seguinte). FE na praça, 35 s parado: A, B, C, A, B, C, com **C** = B mais `EDEN_SPECULATIVE_HANDLES=1` (build em `a01f525f` ou depois; no C, o motivo `handle table GPU-modified` de `lend draw` e avisos `[SpeculativeHandles]`). De uma partida A de cada jogo, copie três linhas `Write page census` da janela da cena.
- Em cada partida: quadro, `1% low`, `>40 ms/min`, `Threads:`, `Back thread` e, da linha `Render thread`, os alcances
  `query`, `memory flush` e `wait for idle` por segundo. Imagem: já conferida pelo usuário com todas juntas.
- **Mande:** `logs -Push`; relato numa subseção nova de `critical-path-study.md` (rótulo 10.x livre do `origin/dev`),
  com a mediana de A e de B por jogo. Sem leitura; uma linha no `validation-log.md`.

## 1b. Depois do grupo: a render e o Fortune's Eden (`critical-path-study.md` 10.109)
- **Mod `60 FPS` do FE** (`tools/windows/mods/04007EF01F8AE000/README.md`): instale e confira as duas linhas de log do README e o FPS acima de 30. Funcionou: fica ligado nas partidas do FE abaixo, nos dois braços.
- **Nosso build, `medio`:** `EDEN_POLICY=render_thread=off` contra o padrão, alternados. FE na praça 35 s: off, on, off, on. Ocarina embaixo da sacada 60 s: off, on, off, on. Confira a linha `[RenderThread]` de cada braço.
- **Binário do Fortune's Eden** (o usuário diz a pasta; se não disser, pule e relate): FE na praça, 35 s, com `EDEN_BACK_THREAD_STATS=1`: padrão; depois uma partida com cada chave em `0`: `EDEN_SPECULATIVE_HANDLES`, `EDEN_CPU_WRITE_HOLD`, `EDEN_MACRO_WRITE_SINK`, `EDEN_INLINE_DEFER`. De cada log: `Back thread:` e o FPS. Relato: 10.x nova.
- **Primeiro, antes do item 1: medidas da desserialização** (`critical-path-study.md` 10.123; chaves em `windows-pending.md`): FE com o mod (35 s) e Ocarina (60 s; sem M1 e M5), **uma chave por braço**, alternando com o padrão. Mande `Split drains by caller` e `Cache locks`. Relato: 10.x nova.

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
