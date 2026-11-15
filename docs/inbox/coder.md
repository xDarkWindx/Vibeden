# Pedido em aberto ao codador

**Um pedido, em lote (planejador, 2026-11-15).** Duas partes independentes, commits separados, um build. O histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela).
Lote: (A) recusas do tradutor nativo que só aparecem no Ocarina com `cut` (a folhagem); (B) medida do custo do consumidor no Bananza.
Leia: `docs/gpu-produced-data-plan.md` 15.50, 15.51 (os dois blocos de pedido) e 15.52 (decisões e as recusas de compute).

(A) Classe: caminho curto de porte (AGENTS.md 4, forks primeiro); revisão do diff.
 1. `UP2UR` (0x883) com máscara geral, como o bloco de 15.51 (origem: Fritchii `nx2` f66ea63; conferir no Lichii, que vence em conflito). Teste com as palavras do programa de task, máscara 1 igual a hoje, mutação no deslocamento. `RECORD_REVISION` e `fingerprint.sh write`.
 2. As outras recusas, gráficas e de compute (lista em 15.51 e 15.52; os programas no `docs/dumps/shaders.zip`, chegada `2026-11-15-ocarina-cut-430c392`): para cada uma, a condição de `control_scope.h` / `operands.h` que quebra e o que a referência faz; porte se couber no caminho curto; senão, parar e relatar.
(B) Classe: localizada (só estatística). As contagens de 15.48 item 1 (entradas positivas que começam dentro de dados de método; delas, macro do 3D e inline do compute) mais (a), (b) e (c) de 15.51, na linha básica do item. Teste no `back-stats-harness`; mutação que derrube.

Lembrete: mensagem que toca `src/` começa com `[EMULATOR CODE] `.
Onde trabalhar: branch criado do `dev`. O planejador lê e integra.
Pare: no fim; numa recusa cujo porte mude contrato ou caminho comum; por lacuna de contrato.
Resposta: relato modelo 4.2 de `docs/handoff-template.md` como 15.53, a linha no `validation-log.md`, `fingerprint.sh check` e `msvc-check` (também com as macros do Qt).
```
