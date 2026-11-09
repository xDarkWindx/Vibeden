# S10.2 — evidência da entrega (codador A, 2026-11-09)

Base `3151150`. Corpus `dump ocarina.zip`, 85 programas (SHA-256 `d55946d5f2dbdc6bed83fdb448cbfb6a550db6ee695a1cdbafb727dabc5395b4`).
Referências só leitura: Eglantine `78743f3`, Lichii `nx2` `a551b80`; `tools/native-lowering-diff` (a Lichii compila com o mesmo
driver `-DEGLANTINE`) aceita 68/85 nas duas, o mesmo conjunto. Os 17 recusados por elas têm "native program has no unconditional EXIT".

## Palavras reais (corpus) por família

| Família | Palavra (w0 w1 w2) | Programa |
| --- | --- | --- |
| handle uniforme ARRAY_2D | `18172f60 b0000821 089e01ff` | 1155bba200@2e0 (30 programas) |
| FRND cbuf | `00077b07 01403000 00205000` | 114fc8de00@100 |
| USHF registrador / imediato | `3f047299 00000005 08010604`; `05047899 0000000c 0800163f` | 11495d9500@50; 11767bb700@240 |
| RED com offset | `ff00798e 00000409 0c10e704` | 11495dc900 |
| TLD com offset | `04047b66 30000c02 049e18ff` | 114946e800@1f0 |
| gather | `180c7b63 30800e1c 001e4f0e`; `0a0c7b63 30003000 001eaf0d` | 11496d8200; 1148dd5300 |
| REDUX.MIN.S32 | `000573c4 00000000 00010200` | 114946e800@260 |
| HSETP2 imediato | `0f007434 2e662e66 03904000`; `…00f44820` | 1148db9400@a20, @a30 |
| STG RZ 128 | `00007386 000000ff 0010ad00` | 11493a4b00@160 |
| shadowing | `92eb7808 3f800000 05800000`; `d0017827 38e38e39 078e00ff`; `e4e47381 00000000 001ead00`; `001a7213 000000ce 00000000`; `00c87919 …`; `ffd27807 00000001 07000000`; `d2ac7224 000000ac 078e02ff` | 114dcdb400, 296cac7500, 114ecc8400, … |
| RED uniforme MIN.S32 | `ff00098e 00000001 0c90e304` | 114946e800@290 |
| LOP3 com predicado | `06087212 000000ff 0780fa07` | 1148db9400@1750 |
| TEX 3D LL | `10047b60 40800814 019e11ff`; `080b7b60 5080080a 019e01ff` | 11486f9600@190, @3e0 |

## Método

- Aceitos por commit (mesmo driver, após cada commit): 22, 62, 64, 66, 69, 69, 71, 71, 71, 72, 75, 75, 76, 77, 78, 79.
- Regressão: `ir_suite.sh` (objetos do repositório) construído na base `25a5642` (worktree) e no final; cada caso rodado sozinho
  (`--list-tests`, nome escapado). 312 casos na base, 344 no final; nenhum caso da base mudou de resultado; os 6 não verdes são os mesmos
  (SIGSEGV de símbolos de backend nos cinco já listados em S10.1.1 e o ballot, 134).
  Um passe intermediário apontou três casos antigos que passaram a falhar (compare livre/FTZ do HSETP2 aceitava o FTZ; o gather aceitava
  o modo de profundidade que um teste antigo exigia recusado; o TEX geral aceitava cubo-array LZ): o HSETP2 voltou a recusar FTZ, o TEX
  geral ficou restrito às formas da captura e a asserção do gather foi atualizada de propósito (declarado no commit).
- Mutações: `tools/native-shader-harness/s10_families_mutants.py` (um bloco por família; `ir_suite.sh` antes). Bateria final, por
  asserção: shadowing 7/7, HSETP2 2/2, RED uniforme 1/1, LOP3 2/2, TEX 2/2, controles 0. As famílias anteriores ao pedido de simplificação:
  handle uniforme 4/4, FRND 6/6, shift 8/8, RED offset 4/4, TLD 5/5, gather 10/10, REDUX 6/6, HSETP2 compare 3/3, STG 3/3, shadowing 1ª 4/4.
  O mutante da contagem de dados do LDG é equivalente (a lowering já alinha o destino a um quarteto) e ficou de fora.
- S10-B1: `RescalingPass` real sobre um programa fragment; duas cópias mutadas à mão de `rescaling_pass.cpp` caem por asserção.

## Limites

Sem MSVC, Vulkan/driver, GPU, jogo, A/B ou sanitizer novo. Os testes de valor usam a máquina escalar/warp do próprio arquivo de teste
(estendida com XOR do warp e comparações de half, dito nos commits); aceitar não prova imagem.
