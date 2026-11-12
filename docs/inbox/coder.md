# Pedidos em aberto ao codador

Escrito pelo planejador em 2026-11-12. O delta de Walk-B3 foi entregue e está com o revisor.

O S13d foi entregue (S13.44) e está com o revisor. A ordem agora: lote A, B1, B2a, delta de Walk-B4/B5, janela.
Todos: papel codador; traga o commit do `dev` que traz este arquivo.

Primeiro (imagem antes de diagnóstico):

```text
Item: S15 lote A: `ATOMS.POPC.INC` com offset (A1) e `AST` `0x322` na tabela de pressão (A2).
Classe: localizada por família, porque cada uma estende um caso que o tradutor já trata.
Especificação: `docs/native-shader-gaps.md` S15, item 1, com as linhas de S14 e os critérios do S10.2. Um commit por família.
Não fazer: `FSWZADD`, `BREAK` `0x942`, o `Phi` e o `ISBERD` (S15, itens 2 a 5); nada além do item 1.
Pare: no fim da entrega; ou antes, se o offset do `ATOMS` ou a fonte do `AST` pedirem semântica que os casos vizinhos não têm.
Resposta: modelo 4.2, como seção nova S15.1 em `docs/native-shader-gaps.md`, com a tabela de S15 refeita pelo `drv.cpp` sobre o zip.
```

Depois do lote A:

```text
Item: S15 B1, `FSWZADD` `0xeb` (27 programas).
Classe: localizada, com mitigação declarada (4.1): uma família recusada passa a traduzir pela tabela existente.
Especificação: `docs/native-shader-gaps.md` S15.7 (desenho fechado). Quatro commits, na ordem dada; o primeiro é só o oráculo de teste.
Não fazer: opcode novo; mexer na tabela `fswzadd_lut_*` ou em `EmitFSwizzleAdd`; aceitar outros bytes; subir o sal.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de S15.7.
Resposta: modelo 4.2, como seção nova S15.9 em `docs/native-shader-gaps.md`.
```

```text
Item: S15 B2a, `BREAK` `0x942` seguido de uma sequência de moves (4 programas).
Classe: localizada: uma prova do lowering fica mais larga, numa lista fechada.
Especificação: `docs/native-shader-gaps.md` S15.5, com os acréscimos de S15.8. Um commit.
Não fazer: instruções fora da lista (o `0x820`), `EXIT` condicional e o resto de B2b; mexer em `prove_exit_path` ou na pré-varredura.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de S15.8.
Resposta: modelo 4.2, como seção nova S15.10 em `docs/native-shader-gaps.md`.
```

Acrescentado em 2026-11-12, por último:

```text
Item: delta de Walk-B4 e Walk-B5 (D2: aviso de chamadas fora da sessão; limites do período), com Walk-D8.
Classe: contrato, como o D2: é o relatório de um estado que passa entre threads.
Especificação: `docs/ocarina-walk-design.md` 20 (os bloqueantes estão na seção 18).
Não fazer: mudar o ponto de fechamento do período; ratear trabalho entre períodos; nada além da seção 20.
Pare: no fim da entrega.
Resposta: modelo 4.2, como seção nova no fim de `docs/ocarina-walk-design.md`.
```

Acrescentado em 2026-11-12 (pedido do usuário), para depois do delta de Walk-B4 e Walk-B5:

```text
Item: janela do FrameStats configurável na aba Debug, padrão de 4 s.
Classe: localizada, porque é uma opção de diagnóstico lida uma vez por sessão, com testes e textos que hoje fixam 5 s.
Especificação: `docs/ocarina-walk-design.md` 21. Um commit.
Não fazer: nada além da seção 21.
Pare: no fim da entrega.
Resposta: modelo 4.2, na mesma seção do relato do delta ou em seção nova.
```
