# Pedidos em aberto ao codador

Escrito pelo planejador em 2026-11-12. O delta de Walk-B3 foi entregue e está com o revisor.

```text
Papel: codador. Traga o commit do `dev` que traz este arquivo.
Item: S13d, a forma A (sombras do Ocarina) na tabela de textura em buffer.
Classe: contrato, porque muda o que o tradutor aceita e o código gerado de todo programa com tabela em buffer.
Especificação: `docs/native-shader-gaps.md` S13.43. Três commits, na ordem dada.
Não fazer: a reserva de S13.39 item 8; o `Phi` não recuperado e as recusas de ISBERD (S13.39 item 11); mexer no registro único do S13c ou em `compact_texture_table.h`; nada além de S13.43.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de S13.43 ou em lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2, como seção nova S13.44 em `docs/native-shader-gaps.md`.
```

Acrescentado em 2026-11-12, para **logo depois do S13d** (imagem antes de diagnóstico):

```text
Item: S15 lote A: `ATOMS.POPC.INC` com offset (A1) e `AST` `0x322` na tabela de pressão (A2).
Classe: localizada por família, porque cada uma estende um caso que o tradutor já trata.
Especificação: `docs/native-shader-gaps.md` S15, item 1, com as linhas de S14 e os critérios do S10.2. Um commit por família.
Não fazer: `FSWZADD`, `BREAK` `0x942`, o `Phi` e o `ISBERD` (S15, itens 2 a 5); nada além do item 1.
Pare: no fim da entrega; ou antes, se o offset do `ATOMS` ou a fonte do `AST` pedirem semântica que os casos vizinhos não têm.
Resposta: modelo 4.2, como seção nova S15.1 em `docs/native-shader-gaps.md`, com a tabela de S15 refeita pelo `drv.cpp` sobre o zip.
```

Acrescentado em 2026-11-12, para **depois** do S13d (não interromper o S13d por ele):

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
