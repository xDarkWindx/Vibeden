# Pedidos em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo.

**Delta de 7.11-B4 (diff).** Commit `58d4021`. Leia, em `docs/gpu-contract-inventory.md`, 7.11.14 (seu parecer, o
"fecha quando"), 7.11.15 ("Decisão sobre o parecer": staging adiado em todo envio de `RefreshContents`; D6 sem mudança;
D7 adiado) e 7.11.16 (relato). Pergunta: fecha B4, em todo caminho de saída, com teste que falha sem a proteção?
Alcance: só o bloqueante e o que a correção toca. Entrega: parecer curto como seção nova em 7.11 e uma linha no
`validation-log.md`.

**Desenho de P-1 e do lote D1 a D3 (rascunho; classe contrato).** Leia `docs/ocarina-walk-design.md`, seções 1 e 2, e a
evidência em `docs/gpu-contract-inventory.md` 7.10.31 e `docs/perf-ledger.md` 2 ("Plano do quadro andando do Ocarina").
É o porte do relógio de GPU em nanossegundos para canal nativo (zortos `2940d9fab`, `01ee235c1`), como política L4 com
o legado selecionável, mais três diagnósticos que decidem os passos seguintes. Perguntas: as quatro de 1.7; e se D1 a D3
medem o que as seções 3 a 5 dizem que eles decidem. As seções 3 a 6 são pré-desenhos e **não** estão em revisão.
Entrega: parecer como seção nova no fim de `ocarina-walk-design.md` e uma linha no `validation-log.md`.
