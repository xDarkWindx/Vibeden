# Corpus: dump do Ocarina de 2026-11-12 (rejeições nativas)

Origem: `dump_jogos_11-11.zip` (sha256 `d337618f1359c76f…`), enviado pelo usuário com `dump_guest_shaders` ligado.
O zip tem 2050 arquivos, 44 MB: 2009 do Ocarina (`0400486024dec000`), 18 do Kirby Air Riders (`040077201be50000`) e 23 do
`0400d4201c6ea000`.

Está aqui só o que serve de entrada para `tools/native-lowering-diff`:

- 59 `*_rejected_at_<offset>.bin`: código nativo cru (instruções de 16 bytes) de cada programa que o tradutor recusou;
  57 do Ocarina e 2 do Kirby. O nome traz o endereço-base e o offset da primeira recusa.
- 9 `*_brx_stage0.{bin,txt}`: programas com desvio indireto, com a tabela lida do buffer constante.
- `ours-4aeb944.txt`: saída do `drv.cpp` sobre os 59 `.bin` com o `lower_to_maxwell.h` do commit `4aeb944f`
  (`<arquivo> REJ|OK <offset> <motivo>`).

Fora do git, de propósito: 492 `*_fs.ash`, 433 `*_vs.ash`, 118 `*_cs.ash` (Maxwell já traduzido, saída e não entrada) e 465
pares `*_brx_stage4.{bin,txt}` (15 MB, programas que o tradutor aceitou). Estão no zip original do usuário.

Uso: `sh tools/native-lowering-diff/run.sh tools/native-lowering-diff/corpus/2026-11-12-ocarina <src do Eglantine>`.
Análise: `docs/native-shader-gaps.md` S14.
