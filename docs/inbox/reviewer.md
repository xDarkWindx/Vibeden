# Pedido em aberto ao revisor

Cinco diffs entregues em 2026-11-12, numa rodada (um parecer por peça, [B] e [D]; pode ser um commit só). O planejador
leu os relatos e os `--stat`; não repetiu harness nem mutação. Imagem primeiro:

1. **S15 lote A** (`ccb27b3`, `1f3d433`; relato `native-shader-gaps.md` S15.1; especificação S15 item 1, critérios do
   S10.2). Localizada. Conferir: o offset do `ATOMS` sem `stride` e a recusa dos outros; a entrada do `AST` na tabela
   de pressão e o S9-B1.
2. **S15 B1** (`e660f99`, `50d8660`, `08fa37b`, `4ecbce1`; relato S15.9; desenho fechado S15.7). Conferir: S15-B1 (o
   oráculo segue a tabela; mutação), o par `0xd7` + `LOP32I.XOR`, o rastro de 4.1, T1b. Lacunas ditas: o guard só é
   conferido palavra a palavra (T2); o frontend direto não tem caso.
3. **S15 B2a** (`16ba3cd`; relato S15.10; S15.5 com S15.8). Conferir: S15-D2 (tamanho antes de cada leitura), a lista
   fechada, os 497 programas com a mesma saída. Lacuna dita: T1 confere caminho, não valor.
4. **Delta de Walk-B4 e Walk-B5, com Walk-D8** (`b74334e`; relato `ocarina-walk-design.md` 22; pedido na seção 20).
   Só o delta dos dois bloqueantes.
5. **Janela do FrameStats como opção de Debug** (`dcf8ee1`; relato seção 23; pedido na seção 21). Localizada.
   `configure_debug.cpp`, `.ui` e `shared_translation.cpp` não compilam na nuvem.

Achado dos relatos, fora dos diffs: com o B1, 4 dos 27 programas passam a parar em "native barrier cancellation mode"
(`BREAK` de token 2; S15.9). É a família de S15.11 (formas D a I), fora da fila; não é pedido de revisão.
