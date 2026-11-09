# Vídeo do Switch 2: inventário e plano (planejador, 2026-11-09)

Pedido do usuário: parar de tratar vídeo sintoma a sintoma. Aqui ficam todos os defeitos de vídeo conhecidos, a cadeia inteira e a ordem
para fechá-la com testes que protejam o resto.

## 1. Por que "só tocar vídeo" dá tanto problema

No Switch 2 o vídeo não é um bloco só. Cada elo é nosso, escrito ou adaptado aqui, e um defeito em qualquer um aparece como "vídeo errado":

1. **Serviço** `INativeVideoDecoder` (HLE, `core/hle/service/am/service/native_video_decoder.cpp`): o protocolo (Initialize, Configure,
   Submit, Register/Release de imagens, fences, Stop/Flush/Finalize, fim de stream) foi reconstruído a partir do comportamento dos jogos
   e do Eglantine, não de documentação.
2. **Decodificação** AV1 (libgav1; FFmpeg/dav1d opcional, O1g), H.264 e VP9 pelo FFmpeg.
3. **Entrega do quadro** à memória do jogo: layout do pool (NV12 pitch-linear ou BGRA block-linear) e o descritor que o jogo lê.
4. **Coerência** CPU→GPU: o serviço grava pela CPU; a GPU precisa ver a gravação.
5. **Pós-processamento do próprio jogo** na GPU: shaders de compute do jogo (conversão, escala com rede neural/HMMA), que passam pelo
   tradutor nativo e pelos caches (O0.13).
6. **Apresentação**: o jogo compõe o vídeo na cena.

## 2. Inventário

| # | Sintoma | Jogo | Elo | Estado | Fonte |
| --- | --- | --- | --- | --- | --- |
| V-a | Templo com problema de vídeo | FE | ? | **sem registro nos docs**: descrever (cena, sintoma, build) | relato do usuário, 2026-11-09 |
| V-b | Metade de cima preta | Ocarina | 5 (binding de 8 MiB) | **resolvido** pelo 7.9 | `ocarina-plan.md` O0.13.10 |
| V-c | Metade de cima um pouco mais clara em cenas escuras | Ocarina | 5? | aberto, hipóteses (a)/(b) | O0.15.1 |
| V-d | Tutorial não repete em laço | Bananza | 1 (fim de stream/reinício)? | **sem registro**: descrever | relato do usuário |
| V-e | Tela preta "viva" no fim do vídeo de abertura | Ocarina | 1 (EOS) | contornado por chave `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` (opt-in) | O0.9 |
| V-f | Imagem ociosa devolvida ~41 mil vezes/s depois do vídeo | Bananza | 1 | aberto (desempenho) | `handoff-planner.md` 6 |
| V-g | `Configure` recusa o nome do codec; jogo entra em pânico | Mario Tennis, Kirby | 1 | pedido **V1** | `game-notes.md` V1 |
| V-h | Decodificação AV1 lenta (13–22 ms/quadro com gav1) | Ocarina | 2 | O1g entregue, A/B pendente | O1g |

## 3. Plano

1. **Primeiro, os relatos sem registro (V-a, V-d):** cena, o que aparece, o que deveria aparecer, build e log. Sem isso não há causa.
2. **V1** (já pedido) destrava dois jogos e passa a logar toda recusa do `Configure`.
3. **Fim de stream e reinício (V-d, V-e, V-f) como um item só, com desenho** (AGENTS 2): os três tocam o mesmo trecho (EOS, Flush, Stop,
   reabrir, imagem ociosa). Comparar com o Eglantine, que trata os mesmos jogos. Objetivo: tirar a chave `EOS_RELEASE_NOW` e tornar o
   comportamento certo o padrão, com A/B.
4. **Banco de prova do serviço na nuvem:** um teste que conduz o serviço com um vídeo AV1/H.264/VP9 real pequeno por toda a sequência do
   protocolo (configurar, enviar, receber imagens, fim, repetir), conferindo fences, imagens e o laço. Hoje cada defeito só aparece no
   Windows, no jogo; com o banco, o laço do Bananza e o EOS do Ocarina viram casos.
5. V-c e V-h seguem nos itens que já existem.
