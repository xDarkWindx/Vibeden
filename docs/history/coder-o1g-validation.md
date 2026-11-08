# O1g — AV1 FFmpeg: validação da entrega

Codador, 2026-11-08. Contrato `97608db` + `718a07e`, O1g.0. Referência esparsa Eglantine `78743f3`,
`nx2_video_decoder.cpp/.h`, seleção de pacote e entradas FFmpeg da raiz. Commits: pacote `2bc8cce`, backend `f0f7edb`,
testes `3e36c46`. Rebase preserva o trabalho remoto de shaders; nenhum arquivo desse trabalho foi editado por esta entrega.

## Ambiente e o que compilou

`apt-get install -y catch2 libboost-dev libfmt-dev` foi tentado (inclusive fora do sandbox) e recusado por permissões do
dpkg, sem sudo no ambiente. Usadas as dependências locais já montadas em `/workspace/work/deps`: Catch2 3.7.1,
Boost 1.83; fmt 10.2.1 e SPIR-V headers do harness existente. GCC 14.2, C++20; `-no-pie` no wrapper local de compilação.
Headers gav1 da revisão vendida `c1deec657b32b911920c78e078cfd089faa77200`, obtidos do archive oficial Chromium.
Nenhum desses arquivos de dependência entrou no git.

- `native_av1_decoder.cpp`: objeto completo e link real nos testes com o pacote Takoroka AV1.
- `native_video_decoder.cpp`: sintaxe e objeto completo GCC `-O0`, tipos reais, depois de obter os headers gav1.
- `host1x/ffmpeg.cpp` **inalterado**: sintaxe e objeto completo GCC `-O0` contra o pacote novo.
- Não houve link de emulador, build CMake completo, MSVC, reconstrução do fonte FFmpeg/libgav1 ou GPU real.
  Os archives pré-compilados do pacote não são instrumentados por sanitizer.

## Pacotes e capacidades

Linux e Windows `Takoroka/ffmpeg-av1` **9.0.2-av1-1** baixaram sem bloqueio de rede; os SHA-512 conferem com os assets
`.sha512sum` da mesma release:

| Artefato | SHA-512 |
| --- | --- |
| linux-amd64 | `507495643462b6bac1f911547b53875087769bd353eb6642b22296d278d67792b272173174f8f6ca4b44b841141881a8394eeda7553752521d88a21ad991073e` |
| windows-amd64 | `caa7b5f074de786e19ce897d4289a22a85d78a82af483fbee2c2a7a06191685b8d38b62be6ee21e67ff01e84e0241da9eb93a8a778c6c6cfc225e18f57624e68` |

**Executado no Linux:** enumeração por `av_codec_iterate` e `avcodec_get_hw_config`: h264 (cuda/vaapi/vulkan),
vp8 (vaapi/cuda), vp9 (cuda/vaapi/vulkan); AV1 **só libdav1d**, sem configuração de hardware. O teste versionado
confere que os três decoders usados pelo VIC e suas configurações de hardware seguem presentes. O caminho de
hardware/C API continua disponível para esses codecs; não foi modificado. O pacote atual crueter-ci também foi
baixado para comparação do manifest, sem alegar benchmark entre pacotes.

**Inspeção, sem executar Windows:** `ar t avcodec.lib` mostra libdav1d e seus objetos embutidos, sem `av1dec.o`;
`strings` encontra `ff_libdav1d_decoder`, `ff_h264_decoder`, `ff_vp8_decoder`, `ff_vp9_decoder`,
`ff_h264_nvdec_hwaccel` e `ff_vp9_nvdec_hwaccel`, sem símbolos de decoder/hwaccel AV1 de hardware.
Logo o pacote fixado não demonstra o terceiro braço GPU: no Linux é indisponível por enumeração executada; no
Windows a inspeção indica a mesma limitação, a confirmar no log MSVC. Não se inventa GPU nem se muda o pacote
para outra versão: a seleção pede hardware real, falha visivelmente e o serviço abre gav1.

## Testes e mutações

`NATIVE_AV1_FFMPEG=<pacote Linux descompactado> ASAN_OPTIONS=detect_leaks=0 sh tools/native-av1-harness/run.sh`:
**6 casos/227 asserções por execução**, `-O2` e ASan+UBSan, sementes 1/11/12 (**6 execuções**, saída 0).
Vazamento não medido. Fonte dos testes em `src/tests/video_core/native_av1.cpp`, incluído no alvo `tests`.

O fixture contém três quadros AV1 64×64 lossless com Y/Cb/Cr constantes diferentes, codificados com libaom e
comparados byte a byte ao YUV original por decodificação independente do FFmpeg do sistema. A primeira geração
retagava a entrada sem especificar a matriz da fonte e alterava as cores; isso foi corrigido na geração, não no
oráculo nem no adaptador. Comandos e valores estão no header versionado do fixture. Teste confere todos os bytes,
identidade/timestamp por `opaque_ref`, planos, tags de cor, EOS/reinício, reset e erro de pacote inválido.
Outros casos: seleção exata/padrão gav1, padding/stride negativo, dimensões ímpares, separação Cb/Cr NV12,
rejeição sem publicar quadro parcial e hardware indisponível com motivo. Falta executar o ramo GPU bem-sucedido.

`NATIVE_AV1_FFMPEG=<pacote> python3 tools/native-av1-harness/mutants.py`: **8/8** mutações aplicadas, compiladas e
derrubadas por CHECK/REQUIRE, **9** combinações de caso/mutação; controle **0/6** em cada um dos três grupos,
executor comum **10/10 por grupo**, protocolo 42/42. Nenhuma falha de ferramenta/crash é kill. Sem sanitizer nos mutantes.

| Mutação | Casos que a derrubaram por asserção (isolados) |
| --- | --- |
| `nv12-swapped-chroma` | `native AV1 copies planar and NV12 with padding odd dimensions negative strides and colour tags` |
| `no-stride-validation` | `native AV1 refuses invalid layouts without publishing a partial picture` |
| `wrong-matrix` | `native AV1 copies planar and NV12 with padding odd dimensions negative strides and colour tags`; `native AV1 dav1d decodes real packets with values metadata EOS reset and explicit errors` |
| `range-dropped` | `native AV1 copies planar and NV12 with padding odd dimensions negative strides and colour tags` |
| `default-is-ffmpeg` | `native AV1 backend selection keeps gav1 as default and rejects invalid values` |
| `timestamp-changed` | `native AV1 dav1d decodes real packets with values metadata EOS reset and explicit errors` |
| `reset-does-not-flush` | `native AV1 dav1d decodes real packets with values metadata EOS reset and explicit errors` |
| `hardware-unavailable-without-reason` | `native AV1 GPU selection reports unavailable hardware or decodes on hardware` |

**Sonda adicional do caso de compatibilidade do VIC:** link temporário do mesmo teste/backend/pacote com
`-Wl,--wrap=avcodec_find_decoder` e um TU de rascunho que define
`extern "C" const AVCodec* __wrap_avcodec_find_decoder(AVCodecID) { return nullptr; }`.
O caso `native AV1 package retains the VIC decoders and their hardware configurations` foi executado isolado por
`catch2_executor.run_case`: **kill por REQUIRE**, protocolo fixed42; controle normal sem wrapper já passa no harness.
Isso prova sensibilidade à ausência de decoder no pacote, sem alterar as bibliotecas entregues ou contar crash.
Esta sonda é separada das oito mutações versionadas acima; o wrapper e o binário ficaram só em rascunho.

## Limites

Não se executaram IPC do serviço, thread real do emulador, teardown de emulação ou jogos. O adaptador aceita os
layouts 8-bit YUV420P/YUVJ420P/NV12; outro layout/profundidade/stride é erro explícito, sem mudar o conversor.
A interface do serviço entrega no máximo uma imagem por temporal unit: mais de uma saída do FFmpeg no mesmo input
é recusada explicitamente e chega a decode_error, nunca descartada em silêncio. O fixture real validou uma por input,
com EOS sem quadro retido, usando low delay. Streams reais, hardware, Flush/Stop e reinício continuam gates Windows.
