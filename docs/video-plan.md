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
| V-a | Templo (vídeo) | FE | 1 | **resolvido no eden-fefw**; o registro está só no git e nos comentários: `0b1ba0d` (2026-10-31, suporte NS2 e FE), clipe de seleção de personagem com Flush/Start em laço (`native_video_decoder.cpp:1008-1020`, `db1bbf8`), imagens devolvidas sem terem saído (`:795-803`, `e75ce0c`) | git |
| V-b | Metade de cima preta | Ocarina | 5 (binding de 8 MiB) | **resolvido** pelo 7.9 | `ocarina-plan.md` O0.13.10 |
| V-c | Metade de cima um pouco mais clara em cenas escuras | Ocarina | 5? | aberto, hipóteses (a)/(b) | O0.15.1 |
| V-d | Vídeo do tutorial no canto (soco) travava; destravado, toca **uma vez só** em vez de repetir | Bananza | 1 (fim de stream, Flush e reenvio) | aberto. Histórico no git: `8a5a9c6` (descartar trabalho em curso no Flush; o painel tocava uma vez), `e8674d5` (H.264 termina no último quadro, sem quadro vazio extra), `24b29c8` (decodificar à frente; reiniciar o laço com as duas imagens cheias travava), `d03d95d` (`EOS_RELEASE_NOW`: o painel girava devolvendo imagens depois do fim). Comentários em `native_video_decoder.cpp:296-306,680-686,764-775,948-958`. Falta saber se a repetição falha com a chave, sem ela, ou nos dois | relato do usuário, 2026-11-09 |
| V-e | Tela preta "viva" no fim do vídeo de abertura | Ocarina | 1 (EOS) | contornado por chave `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` (opt-in) | O0.9 |
| V-f | Imagem ociosa devolvida ~41 mil vezes/s depois do vídeo | Bananza | 1 | aberto (desempenho); a linha de log sai em `native_video_decoder.cpp`, ramo `idle_releases` | `handoff-planner.md` 6 |
| V-g | `Configure` recusa o nome do codec; jogo entra em pânico | Mario Tennis, Kirby | 1 | pedido **V1** | `game-notes.md` V1 |
| V-h | Decodificação AV1 lenta (13–22 ms/quadro com gav1) | Ocarina | 2 | O1g entregue, A/B pendente | O1g |

## 3. Plano

1. **Registro:** V-a e V-d estão agora ligados ao histórico do git. Para V-d falta uma rodada do Bananza no tutorial, com e sem
   `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`, com `Service.AM:Debug` no filtro, para ver a sequência Flush/Start/Submit/Release no fim do primeiro laço.
2. **V1** (já pedido) destrava dois jogos e passa a logar toda recusa do `Configure`.
3. **Fim de stream e reinício (V-d, V-e, V-f) como um item só, com desenho** (AGENTS 2): os três tocam o mesmo trecho (EOS, Flush, Stop,
   reabrir, imagem ociosa). Comparar com o Eglantine, que trata os mesmos jogos. Objetivo: tirar a chave `EOS_RELEASE_NOW` e tornar o
   comportamento certo o padrão, com A/B.
4. **Banco de prova do serviço na nuvem:** um teste que conduz o serviço com um vídeo AV1/H.264/VP9 real pequeno por toda a sequência do
   protocolo (configurar, enviar, receber imagens, fim, repetir), conferindo fences, imagens e o laço. Hoje cada defeito só aparece no
   Windows, no jogo; com o banco, o laço do Bananza e o EOS do Ocarina viram casos.
5. V-c e V-h seguem nos itens que já existem.

## VIC e apresentação: achados do revisor (2026-11-09)

Varredura sobre `1d764f1`, após ler o AGENTS atualizado. São **defeitos de correção do emulador**,
preexistentes, encontrados por leitura dos produtores, dimensões, alocações e consumidores. Não são
uma nova explicação demonstrada para a tela meia preta do Ocarina: a causa anterior continua sendo
V-b/7.9. Nenhum destes casos foi reproduzido no jogo ou no driver.

As sondas abaixo foram pequenas e dirigidas por suspeitas da leitura. Usaram trechos extraídos do
código desta base, com buffers e estruturas mínimos, compilados com `-O1 -g
-fsanitize=address,undefined -fno-omit-frame-pointer -fno-pie -no-pie`; não executaram o VIC ou o
renderer integrados. A sonda de layout incluiu o header real, com `-O2`. Nenhuma suíte, mutação ou
calibração já relatada foi repetida. Não houve build completo, MSVC, Vulkan/OpenGL real, jogo ou A/B.
A investigação foi encerrada a pedido do usuário; não houve rodada depois desse pedido.

### [B1] Swizzle do VIC lê uma linha inexistente quando a altura é ímpar

**Arquivo:** `src/video_core/host1x/vic.cpp:65`, especialmente a segunda cópia em `:77`;
chamadores NV12 em `:892-893` e ABGR em `:1056`.

**Condição:** saída `Generic_16Bx2`, `out_block_height == 1`, altura ímpar de luma, croma ou ABGR.
`SwizzleSurface` avança duas linhas por iteração e copia a segunda mesmo na última linha ímpar.
Os chamadores alocam o scratch linear por `stride * height`, sem uma linha adicional e sem guarda.

**Efeito:** leitura além do scratch, com possibilidade de queda ou de gravar dados estranhos no
padding da imagem. **Grau: leitura e sonda.** Com pitch de 16 B e altura 1, ASan apontou leitura
de 16 B imediatamente depois do buffer; o controle com altura 2 terminou sem erro. A mesma
pré-condição ausente existe nos chamadores de luma, croma e ABGR.

**Para encerrar:** tratar ou recusar explicitamente a cauda ímpar antes do acesso; cobrir os
consumidores afetados, sem depender de uma capacidade residual maior do scratch.

### [B2] Swizzle rápido usa pitch linear como passo dos blocos

**Arquivo:** `src/video_core/host1x/vic.cpp:81`, com os mesmos chamadores de B1;
referência comum em `src/video_core/textures/decoders.cpp:48`.

**Condição:** pitch alinhado a 16 B, mas não a 64 B, e imagem que passa da primeira faixa de
16 linhas. O avanço `offs_x += out_stride` recebe o pitch linear dos chamadores; o layout
block-linear precisa do passo correspondente à largura arredondada a GOB de 64 B.

**Efeito:** linhas vão para posições erradas, podendo sobrepor dados já escritos e deixar outras
partes vazias, sem necessariamente cair. **Grau: leitura e sonda comparativa.** O helper extraído
foi comparado com `SwizzleImpl<true, 1>` extraído do decodificador comum, com block-height log2 1
e altura 32: pitches 16 e 80 produziram, respectivamente, 512 e 1.792 bytes diferentes; pitches
64 e 1.920 foram idênticos. Entradas e saídas tinham capacidade suficiente e o mesmo conteúdo
inicial. Isto demonstra uma divergência entre caminhos para dimensões aceitas, sem atribuí-la
a um jogo específico.

**Para encerrar:** o caminho rápido deve preservar o endereçamento do layout comum para pitches
aceitos, ou encaminhar explicitamente as formas que não suporta ao caminho correto.

### [B3] Escrita NV12 não limita a crominância nem trata largura ímpar

**Arquivo:** `src/video_core/host1x/vic.cpp:697-712`, conversão escalar em `:854-865`,
alocações e chamadas em `:885-887` e `:915-917`.

**Condição:** a superfície é limitada só pelas dimensões da luma, enquanto a alocação de croma
usa seus próprios campos. Uma crominância pequena continua recebendo as linhas derivadas da
superfície. Além disso, o laço escalar avança `x += 2` e acessa `x + 1` mesmo com largura ímpar.
Não há validação dessas relações antes da conversão; o caminho SIMD também escreve croma sem
conferir sua capacidade.

**Efeito:** escrita além do scratch de croma ou leitura além de `output_surface`, com queda ou
imagem corrompida. **Grau: leitura e sondas do laço escalar extraído.** Superfície 2×4, luma
com pitch 16 e croma com pitch 16/uma linha: ASan apontou escrita no byte 16 de uma alocação
de 16 B. Superfície 3×2, com planos de destino suficientes: ASan apontou leitura de 2 B
depois dos seis pixels da origem, no acesso ao segundo pixel do último par.

**Para encerrar:** validar a relação entre superfície, luma e croma e tratar ou recusar a cauda
ímpar antes da escrita, tanto no caminho escalar quanto no SIMD. Não truncar silenciosamente
a imagem para fazê-la caber.

### [B4] Composição soma o recorte duas vezes e copia interseção vazia

**Arquivo:** `src/video_core/host1x/vic.cpp:460-497`; origem/destino e acessos SIMD em
`:552-570`, escalar em `:672-681`, cópia sem matriz em `:685-690`.

**Condição:** com matriz de cor, `src` já contém `source_left` e `dst` já contém `rect_left`,
mas `x` começa em `source_left` e é somado novamente aos dois. Um recorte horizontal diferente
de zero pode ultrapassar a linha e, na última linha, a alocação. Além disso, sem matriz,
`copy_width` subtrai extremos sem garantir interseção não vazia; `work_width`, calculado com
limite inferior zero, não é usado para impedir a cópia. Os limites também são recortados pela
superfície de saída sem garantir os limites da superfície de entrada.

**Efeito:** pixels deslocados, acesso fora da superfície e possível queda. **Grau: leitura e
sondas.** A função `Blend` foi extraída com estruturas mínimas e SIMD desativado. Com superfícies
16×2, matriz identidade e extremos que resultam no intervalo horizontal [8,16), ASan apontou
leitura depois do último pixel. Sem matriz, fonte [0,16), destino [8,16) e alvo [0,4) são
retângulos individualmente não invertidos, mas sua interseção fica vazia: a subtração sem sinal
produziu uma cópia enorme, interceptada por ASan como `memcpy-param-overlap`.
O erro de offset também está presente por leitura no caminho SIMD; ele não foi executado.

**Para encerrar:** respeitar as coordenadas de origem e destino uma única vez, os limites de
ambas as superfícies e o caso de interseção vazia antes de formar índices ou tamanhos de cópia.

### [B5] Desentrelaçamento Bob ignora o limite da superfície de destino

**Arquivo:** `src/video_core/host1x/vic.cpp:369-376`, `:396-412`.

**Condição:** o quadro decodificado é mais alto que o slot. O código calcula
`in_luma_height = min(frame height, out_luma_height)`, mas o laço `DecodeBobField` usa
`in_chroma_height * 2`, derivado do quadro inteiro. Também duplica a linha do campo sem
conferir a capacidade restante. Weave, BobField e os modos que reutilizam essa lambda são
afetados no ramo planar.

**Efeito:** escrita além de `slot_surface`, com possível queda. **Grau: leitura e sonda da
lambda extraída.** Origem planar 2×4, destino 2×2, campo superior: ASan apontou escrita de
2 B depois dos quatro pixels do destino. Os planos de origem tinham capacidade suficiente.

**Para encerrar:** limitar as linhas processadas e duplicadas à origem e ao destino reais,
incluindo a última linha e a paridade dos campos; não basta calcular um limite e ignorá-lo.

### [B6] Vulkan conserva staging antigo quando muda só o stride

**Arquivo:** `src/video_core/renderer_vulkan/present/layer.cpp:169-182`, `:198-211`,
`:287-293`, `:337-354`.

**Condição:** outro framebuffer mantém largura, altura e formato, mas aumenta o stride.
`RefreshResources` retorna sem recriar o staging, embora `CalculateBufferSize`,
`GetRawImageOffset` e a extensão do `subspan` dependam do stride recebido naquele quadro.
A composição recebe largura e stride separadamente
(`src/core/hle/service/nvnflinger/hardware_composer.cpp:127-130`).

**Efeito:** offsets e spans podem ultrapassar a alocação antiga; o fallback passa a escrever
fora do staging e pode cair. **Grau: leitura do caminho completo e sonda aritmética/executável
do consumidor, sem Vulkan real.** Para largura 16, altura 256, 4 B/pixel e três imagens, a
alocação feita com stride 16 tem 49.152 B. Depois de mudar para stride 32, a imagem de índice
2 começa em 65.536 B. Aplicar esses tamanhos ao `SwizzleImpl<false, 4>` extraído produziu SEGV
por escrita sob ASan. O `subspan` já viola sua pré-condição antes dessa escrita; a sonda não
representa uma execução integrada de `RefreshResources`.

**Para encerrar:** a validade/capacidade dos recursos precisa acompanhar todos os parâmetros
que determinam seus tamanhos e offsets, incluindo a mudança isolada de stride.

### [B7] Fallback de apresentação perde o stride ao desswizzlar

**Arquivo:** `src/video_core/renderer_vulkan/present/layer.cpp:346-354`;
`src/video_core/textures/decoders.cpp:185-195`.

**Condição:** `AccelerateDisplay` não fornece uma imagem e o framebuffer tem stride físico
maior que a largura visível, com diferença que muda a quantidade de GOBs por faixa. O fallback
dimensiona a origem por `framebuffer.stride`, mas chama `UnswizzleTexture` com
`framebuffer.width`. Essa API deriva o passo dos tiles da largura recebida; o tamanho maior
do span não corrige o endereçamento.

**Efeito:** faixas posteriores são lidas do lugar errado, produzindo imagem parcial ou
corrompida sem necessidade de queda. **Grau: leitura e sonda do endereçamento comum extraído.**
Imagem visível 16×256, 4 B/pixel, block-height log2 4, stride físico 32 pixels: produzir os
tiles com passo 128 B e lê-los com passo 64 B mudou 8.192 bytes da imagem linear. O controle
com stride físico igual à largura foi idêntico. Não houve execução de apresentação na GPU.

**Adjacente, verificado por leitura:**
`src/video_core/renderer_opengl/present/layer.cpp:141-153` também passa a largura visível ao
desswizzle e depois informa `framebuffer.stride` a `GL_UNPACK_ROW_LENGTH`, embora a saída
linear do helper seja compacta pela largura. A correção deve conferir também esse consumidor;
OpenGL não foi executado.

**Para encerrar:** preservar separadamente largura visível, pitch físico da origem e pitch
linear entregue à cópia, com caso que atravesse uma faixa de blocos e tenha padding de linha.

### [B8] Limite adjacente: pool NV12 aceito não satisfaz o mapeamento de página

**Arquivo:** `src/core/hle/service/am/service/native_video_layout.h:89-101`;
`src/core/hle/service/am/service/native_video_decoder.cpp:1331-1337`, `:1418-1431`;
`src/core/hle/service/nvdrv/devices/nvhost_as_gpu.cpp:194-201`.

**Condição:** o layout NV12 aceito pode ter `image_bytes` e `image_stride` não múltiplos de
4 KiB. `CreateImagePool` aceita esse layout com memória suficiente; `MapGpuImage` repassa
exatamente esses tamanhos/offsets a `MapNativeImage`, que exige alinhamento de página para
ambos. Não há adaptação entre os contratos.

**Efeito:** o pool é criado, mas sua imagem não pode ser mapeada na GPU; o serviço devolve
`OutOfResource` para uma incompatibilidade determinística de tamanho. **Grau: leitura dos
chamadores e sonda do header real.** NV12 2×10 com duas imagens foi aceito e produziu tamanho
e stride de 5.120 B, ambos incompatíveis com a guarda de 4 KiB. O controle 1920×1080 produziu
3.317.760 B, alinhados. A sonda não criou um pool nem executou o serviço integrado.

**Para encerrar:** reconciliar o layout anunciado com o contrato de mapeamento, incluindo
offset da segunda imagem e tamanho da última; recusa necessária deve ocorrer explicitamente
na fronteira responsável, sem inventar outro layout silenciosamente.

### [D1] Descritor CPU de pool BGRA continua divergente do conteúdo

**Arquivo:** `src/core/hle/service/am/service/native_video_decoder.cpp:1378-1392`.
**Grau: leitura, achado já registrado em `ocarina-plan.md` O0.13.** O descritor anuncia BGRA
pitch-linear, mas o próprio comentário e o produtor indicam RGBA block-linear. Um consumidor
CPU que use esse descritor obterá cores/posições erradas. Não foi identificado nesta varredura
um consumidor de jogo que efetivamente leia assim; fica como risco conhecido a fechar no
contrato do serviço, sem atribuir a ele o sintoma NV12 do Ocarina.

**Encaminhamento:** os [B] são preexistentes e independentes dos deltas anteriormente aprovados;
entram como itens prioritários do planejador, sem reabrir por associação aquelas entregas.
As correções devem ficar nos contratos de layout/conversão/composição/apresentação responsáveis,
servir a qualquer jogo e demonstrar o caso que falha antes e passa depois. Nenhum código de
produção ou de investigação foi alterado para entrega nesta rodada.
