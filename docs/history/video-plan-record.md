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

