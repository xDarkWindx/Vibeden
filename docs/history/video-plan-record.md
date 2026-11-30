# Registro de `video-plan.md`

Seções movidas de `docs/video-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/video-plan.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### V1.1 Relato: `Configure` do decodificador lê o nome do codec (codador, 2026-11-09; `462d058`, base `aa62109`)

- **Mudança** (`native_video_decoder.cpp`, `Configure`): o nome vem de `ParseVideoCodecName` (novo, puro, `native_video_codec_name.h`): lê **até o primeiro zero**
  (preenchimento e outros tamanhos de buffer não importam; sem zero, vale o buffer inteiro e o log diz "no terminator"), aceita `video/av01` como
  sinônimo de `video/av1`; `video/vp8`, `video/avc` e `video/hevc` são **reconhecidos só para serem nomeados** e continuam recusados (não os decodificamos;
  o H.264 do `Configure` usa o buffer como extradata, não como nome, e esse ramo não mudou). O que já funcionava (`video/av1\0`, `video/vp9\0`, Ocarina e Bananza)
  segue igual; o decodificador AV1, o EOS e o VIC não foram tocados.
- **Toda recusa loga em `Warning`** (`DescribeVideoCodecBuffer`): o nome como texto (bytes não imprimíveis viram `.`), os 16 primeiros bytes em hex, o tamanho do
  buffer e, no ramo adiado, o codec/formatos da inicialização; o ramo sem adiamento, que antes recusava em silêncio, agora também loga.
  Recusa por falha ao abrir o codec (nome aceito) usa a mesma linha ("or failed to open").
- **Teste:** `src/tests/core/native_video_codec_name.cpp` (`[native-video-name]`, 5 casos, registrado em `src/tests/CMakeLists.txt`);
  `sh tools/native-video-name-harness/run.sh` (`-O2` e ASan+UBSan, ordem declarada e sementes 11, 12): 6 rodadas, **5 casos / 39 asserções** cada, saída 0.
  Mutações (`mutants.py`, só por asserção): controle 0/5; **8/8 derrubadas**, inclusive `exact-size-required` (volta a exigir `name\0` exato, 4 de 5 casos) e
  `first-zero-ignored`.
- **msvc-check** (`run.sh aa62109`): `msvc-check: 3 file(s): 2 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 1 non-C++ file(s) out of scope; 0 informational C4244 line(s)`.
  O `native_video_decoder.cpp` não compila nem passa pelo clang na nuvem (falta `libavcodec`): a edição dele foi só conferida por leitura.
- **Windows:** build; `tests.exe "[native-video-name]"`; Ocarina e Bananza com vídeo como antes; Mario Tennis e Kirby passam do vídeo **ou** o log traz
  `native video Configure refused: name "...", head=...` com o nome real, que é o que falta saber.

### V1.2 Parecer do diff V1 (revisor, 2026-11-09; `462d058`, base `aa62109`, sobre `1d04588`)

**Não aprovado: [V1-B1] aberto.** Peça nova, revisão por leitura do diff, do Configure e da
inicialização adjacente, do parser real, dos testes e das receitas. Os arquivos da peça não mudaram
depois de `462d058`. Sem execução de harness, mutações, sanitizer, msvc-check, build, MSVC, jogo ou
A/B nesta revisão; nenhuma sonda de memória no decodificador. Não houve motivo para repetir as
execuções já relatadas em V1.1 e na linha de `462d058` do validation-log.

**Aceitação do nome conferida.** `native_video_codec_name.h:28-45` busca o primeiro zero, compara
somente o nome completo e aceita av1/av01 e vp9, inclusive com preenchimento; prefixos, sufixos e
caixa diferente não viram codecs aceitos. Sem terminador, compara o buffer inteiro. VP8/AVC/HEVC
são classificados, mas não abrem novos decodificadores. `native_video_decoder.cpp:1042-1082` usa o
parser nos mesmos pontos onde usava mime_is; mantém a escolha adiada de VP9/AV1 e o ramo existente
de extradata H.264. O diff não altera EOS, VIC ou o trabalho de decodificação. O formatter limita
texto a 64 bytes, substitui controles e mostra os primeiros 16 bytes em hexadecimal (`:49-62` do
header). A mudança é localizada, sem seleção por jogo.

**[V1-B1] O log de recusa ainda não cumpre V1.** Evidência em
`src/core/hle/service/am/service/native_video_decoder.cpp`:
- `:1100-1104`: com AV1 inicializado diretamente e um nome recusado (por exemplo video/hevc),
  o Warning traz nome/head/tamanho, mas **não o codec da inicialização**, exigido expressamente
  pelo pedido também neste caminho. Só o ramo adiado em `:1074-1079` inclui esse campo.
- `:1082-1099`: nome aceito, mas input_capacity maior que a memória de transferência, deixa
  ResultInvalidSize e não passa por nenhum Warning. A falha de criação do evento em `:1094`
  também deixa ResultOutOfResource sem o diagnóstico pedido.
- `:1038-1041,1107-1112`: configuração repetida/estado inválido deixa ResultInvalidState só em
  Debug; pedido inválido deixa ResultInvalidCombination sem esse log final. Portanto a afirmação
  “Toda recusa loga em Warning” de V1.1 não corresponde ao fluxo completo.

**Critério de encerramento:** toda resposta de erro do Configure tem diagnóstico Warning que
identifica resultado/motivo e o contexto da inicialização; nas entradas com buffer de nome válido,
registrar nome/head/tamanho e codec da inicialização também sem adiamento. Quando pacote/buffer ou
inicialização não estão disponíveis, declarar isso explicitamente, sem forçar leituras de entrada
inválida. Preservar os resultados e os caminhos de sucesso existentes. Conferir por leitura todos
os ramos de saída de erro e cobrir o diagnóstico que for puro, com mutação que retire um campo ou
silencie um caminho derrubando a verificação. A forma da implementação fica com o codador.

**Testes/relato conferidos, sem reexecução.** Os cinco casos usam o header real e cobrem padding,
sinônimos, desconhecidos, ausência de terminador e texto de recusa. As oito receitas incluem a
volta à exigência de tamanho exato e ignorar o primeiro zero; o executor exige falha de asserção.
Contagens e resultados são os de V1.1, coerentes com a linha do validation-log. Esses casos cobrem
parser/formatter, não a seleção dos logs no Configure, por isso não encerram B1. O cpp do serviço
continua sem compilação na nuvem conforme o relato; MSVC e os gates de vídeo/jogos de V1.1 seguem
pendentes. Nenhum achado de memória ou fora do escopo foi acrescentado. `git diff --check` limpo.


<!-- moved from docs/video-plan.md -->

### O0.12 Vídeo: metade preta e stuttering nos forks (planejador, 2026-11-08, só leitura)

**Stuttering do vídeo (hipótese forte, por leitura):** o Vibeden decodifica o AV1 dos vídeos do Switch 2 com o libgav1
em software, 4 threads (`native_video_decoder.cpp:998-999,1136-1137`), e o log mostra 15–29 ms por quadro em ciclos
(O0.6). Eglantine `78743f3` e Fritchii `f66ea63` decodificam pelo **FFmpeg com libdav1d**
(`video_core/host1x/nx2_video_decoder.cpp`, 258/282 linhas) e, com `nvdec_emulation = Gpu`, pela **decodificação em
hardware** do FFmpeg (`HardwareContext`). Para isso trocam o pacote FFmpeg do Windows por um com AV1
(`externals/ffmpeg/CMakeLists.txt:181-188` de lá: `ffmpeg-ci-av1`, `Takoroka/ffmpeg-av1` versão `9.0.2-av1-1` no
`cpmfile.json`); o nosso FFmpeg só habilita h264/vp8/vp9 (`externals/ffmpeg/CMakeLists.txt:268-270`). O dav1d é bem mais
rápido que o libgav1, e o hardware tira a decodificação da CPU: é a diferença mais provável para o vídeo travar aqui e
não lá. O pedido O1e (threads do libgav1) fica como plano B; o caminho dos forks vira O1g.

**Metade preta do vídeo:** os forks não ajudam por leitura, porque a causa (S7) está em três shaders cujos programas
ainda não temos (só o `9657d6d` os grava). O PR #87 (S8.1, S9) tem formas que tocam o mesmo tipo de código (IMAD uniforme
com imediato no somando, sombras de registradores altos), mas não há como afirmar que resolve sem os programas. Evidência
barata: rodar o mesmo vídeo num build do Fritchii ou do Eglantine e ver se a metade de cima aparece; se aparecer, a
tradução deles desses três shaders serve de referência direta.

### O1g. Proposta: AV1 pelo FFmpeg com dav1d (e hardware opcional), como nos forks

Classe localizada, com A/B de "decode ms" e do FrameStats no vídeo de abertura do Ocarina, mais o Bananza (que também
toca vídeo). Partes: pacote FFmpeg com AV1 (porte do bloco de build do Eglantine: pacote independente, só o decodificador
de vídeo o usa, cabe na exceção de porte em bloco do AGENTS 4), e o decodificador AV1 do serviço nativo usando o FFmpeg em
vez do libgav1, com o libgav1 como alternativa por chave declarada até o A/B decidir. **Aprovado pelo usuário
(2026-11-08), para um segundo codador em paralelo com o S9.**

