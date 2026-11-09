# Vídeo do Switch 2: inventário e plano

Pedido do usuário (2026-11-09): parar de tratar vídeo sintoma a sintoma. Este é o doc único do vídeo: a cadeia, todos os defeitos
conhecidos, a ordem para fechá-los e as seções dos itens de vídeo, que antes estavam em `game-notes.md` (V1) e em
`ocarina-plan.md` (O0.12, O1e, O1g), com os mesmos rótulos. Estados: `handoff-template.md` 2. O que falta rodar no Windows:
`handoff-planner.md` 3.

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

## 2. Quadro

### 2.1 Sintomas

| # | Sintoma | Jogo | Elo | Estado | Onde |
| --- | --- | --- | --- | --- | --- |
| V-a | Templo (vídeo) | FE | 1 | `encerrado`; resolvido no eden-fefw, o registro está só no git e nos comentários do serviço (`0b1ba0d`; laço Flush/Start do clipe de seleção de personagem, `db1bbf8`; imagens devolvidas sem terem saído, `e75ce0c`) | git |
| V-b | Metade de cima preta | Ocarina | 5 | `encerrado`; binding de 8 MiB, conserto no 7.9 | `ocarina-plan.md` O0.13.9, O0.13.10 |
| V-c | Metade de cima um pouco mais clara em cenas escuras | Ocarina | 5 (hipótese) | `aberto`; palpite: segundo teto de 8 MiB no ramo não nativo do binding de storage, com teste de uma rodada | `ocarina-plan.md` O0.15.1, O0.15.3 |
| V-d | Vídeo do tutorial (painel do soco) toca uma vez só em vez de repetir | Bananza | 1 | `aberto`; entra no item "fim de stream" | seção 4 |
| V-e | Tela preta "viva" no fim do vídeo de abertura | Ocarina | 1 | `aberto`; contornado pela chave opt-in `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`; entra no item "fim de stream" | seção 4 |
| V-f | Imagem ociosa devolvida ~41 mil vezes/s depois do vídeo | Bananza | 1 | `aberto` (desempenho); entra no item "fim de stream" | seção 4 |
| V-g | `Configure` recusa o nome do codec e o jogo entra em pânico | Mario Tennis, Kirby | 1 | tratado pelo V1 | seção 5 |
| V-h | Decodificação AV1 lenta (13 a 29 ms por quadro com o gav1), congeladas na abertura | Ocarina | 2 | tratado pelo O1g | seção 6 |

### 2.2 Itens

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| V1 | `Configure` (101) lê o nome real do codec e loga toda recusa | `aprovado`; falta o jogo (Mario Tennis, Kirby) | seção 5: V1 (pedido), V1.1, V1.3 (relatos), V1.2, V1.4 (pareceres) |
| O1g | AV1 pelo FFmpeg (dav1d, ou hardware com `nvdec_emulation = Gpu`), escolhido por `EDEN_NX2_AV1_DECODER` | `aprovado`; falta o A/B gav1 × ffmpeg, que decide o padrão e apaga a chave | seção 6: O1g, O1g.0 (pedido), O1g.1 (relato); delta O1g-B1 em `native-shader-gaps.md` S9.2 |
| O1e | Threads do libgav1 | `parado`; plano B se o O1g não resolver | seção 6: O1e |
| Fim de stream e reinício | V-d, V-e e V-f num desenho só | `aberto`; espera a rodada do Bananza no tutorial | seções 3 e 4 |
| Banco de prova do serviço na nuvem | teste que conduz o protocolo inteiro com um vídeo real pequeno | `aberto` | seção 3, passo 4 |
| VIC-B1 a VIC-B8, VIC-D1 | defeitos de correção do VIC e da apresentação, preexistentes, achados por leitura e sonda | `aberto`; prioritários pela regra "crítico continua crítico" (`AGENTS.md` 2), sem pedido | seção 7 |

## 3. Plano

1. **Rodada do Bananza no tutorial** (usuário): com e sem `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`, com `Service.AM:Debug` no filtro,
   para ver a sequência Flush/Start/Submit/Release no fim do primeiro laço. É a evidência que falta para o desenho do passo 2.
2. **Fim de stream e reinício (V-d, V-e, V-f) como um item só, com desenho** (`AGENTS.md` 2): os três tocam o mesmo trecho (EOS,
   Flush, Stop, reabrir, imagem ociosa); a evidência está reunida na seção 4. Comparar com o Eglantine, que trata os mesmos jogos.
   Objetivo: tirar a chave `EOS_RELEASE_NOW` e tornar o comportamento certo o padrão, com A/B.
3. **VIC-B1 a VIC-B8:** abrir como pedidos por contrato (layout e swizzle; conversão NV12; composição; desentrelaçamento;
   apresentação Vulkan e OpenGL; mapeamento do pool), cada um com o caso que falha antes e passa depois (seção 7).
4. **Banco de prova do serviço na nuvem:** um teste que conduz o serviço com um vídeo AV1/H.264/VP9 real pequeno por toda a
   sequência do protocolo (configurar, enviar, receber imagens, fim, repetir), conferindo fences, imagens e o laço. Hoje cada
   defeito só aparece no Windows, no jogo; com o banco, o laço do Bananza e o EOS do Ocarina viram casos.
5. V-c segue em `ocarina-plan.md` O0.15.1; o A/B do O1g e o jogo do V1 estão no lote Windows.

## 4. Serviço: fim de stream e reinício (V-d, V-e, V-f): evidência reunida para o desenho

Tudo aqui é do mesmo trecho do serviço: o tratamento da liberação de imagem (comando de Release) em
`native_video_decoder.cpp`, nos ramos `release_now && stream_ended && idle_stream` e `idle_releases`.

| Fato | Grau | Fonte |
| --- | --- | --- |
| Ocarina, fim do vídeo de abertura, sem a chave: 60 FPS, 120 draws/s, 0 dispatches/s; o jogo devolve a imagem 7 cerca de 2,9 milhões de vezes com a mesma fence | verificado no log, uma rodada | registro do Ocarina, O0.9 |
| Ocarina com `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`: o jogo prossegue | verificado pelo usuário, uma rodada | O0.9 |
| Bananza, depois do vídeo: o jogo devolve a imagem ociosa ~41 mil vezes/s até sair (1,36 milhão em 33 s); cada devolução chama `PumpOutput`; custo de CPU não medido | medido no log, uma rodada | `history/planner-2026-11.md` (zip `...235302`) |
| Bananza, painel do tutorial: travava; destravado, toca uma vez só. Não se sabe se a repetição falha com a chave, sem ela, ou nos dois | relato do usuário, 2026-11-09 | — |
| Com a chave, depois do fim do stream uma liberação completa na hora e a fence passa a ser o valor atual do syncpoint; a sequência recomeça dali | verificado no código | comentário do ramo `release_now` |
| Sem a chave, uma imagem já disponível devolvida de novo recebe a fence que já tinha (um valor novo abriria um buraco na sequência e congelava o jogo); é o caso do Yoshi e do laço Flush/Start do FE | verificado no código | comentário do ramo `idle_releases` |
| Histórico das tentativas no Bananza: `8a5a9c6` (descartar trabalho em curso no Flush; o painel tocava uma vez), `e8674d5` (H.264 termina no último quadro, sem quadro vazio extra), `24b29c8` (decodificar à frente; reiniciar o laço com as duas imagens cheias travava), `d03d95d` (`EOS_RELEASE_NOW`) | git | mensagens dos commits |
| A chave é opt-in; virar padrão é mudança de comportamento e pede validação no Ocarina e no Bananza | regra (`AGENTS.md` 4) | — |

### 4.1 Palpite para o desenho (planejador, 2026-11-09; leitura rápida do código sobre `d94477a`, **hipótese**, nada rodado)

- **Palpite:** V-d, V-e e V-f são um defeito só. Depois do fim do stream nenhum quadro novo chega, então a fence devolvida numa
  liberação de imagem ociosa (ramo `idle_releases`) nunca é alcançada e o jogo fica devolvendo a imagem. A chave completa na
  hora, mas reescreve a sequência (`next_completion_value = reached` e todas as imagens disponíveis), o que pode ser o motivo de
  o painel do Bananza tocar uma vez só.
- **Derruba:** a rodada do Bananza (seção 3, passo 1) mostrar que a repetição falha também sem a chave por outro motivo
  (por exemplo, o jogo nem reenvia dados depois do Flush).
- **Rápido:** no ramo `idle_releases`, quando `stream_ended` e não há entrada pendente, completar a fence na hora sem depender
  da chave e sem chamar `PumpOutput` (é o custo de CPU do V-f). É mudança de padrão: pede A/B e os dois jogos (`AGENTS.md` 4).
- **Elegante:** estado explícito do stream (rodando, drenando, terminado, reiniciado) com a regra da fence por estado, no
  desenho do passo 2, coberto pelo banco de prova do passo 4.

## 5. Serviço: `Configure` e o nome do codec (V1)

### V1. Pedido: `Configure` (101) do decodificador de vídeo aceita os nomes reais (planejador, 2026-11-09; classe localizada)

**Evidência:** G1 rodada 4 e G2: o `Configure` devolve `ResultNotImplemented` e o jogo entra em pânico. Verificado no código
(`native_video_decoder.cpp:1034-1104`): o nome do codec só é aceito se o buffer tiver **exatamente** `"video/av1\0"` ou `"video/vp9\0"`
(`mime_is`, comparação de tamanho exato); um buffer maior com preenchimento, ou outro nome, cai em `ResultNotImplemented` **sem log**
quando a inicialização não foi adiada (só o ramo adiado loga, `:1072-1077`; AGENTS 5.1). O Eglantine `78743f3` lê o nome até o primeiro
zero (`strnlen`) e aceita `video/av01`, `video/av1`, `video/vp9`, `video/vp8`, `video/avc` (H.264) e procura `video/hevc`
(`nx2_gsv.h:2620-2650`, `nx2_video_decoder.cpp:32-46`). Não sabemos ainda qual nome estes jogos mandam.
- Ler o nome até o primeiro zero; aceitar os sinônimos de AV1 (`av01`); manter o que já funciona (Ocarina, Bananza).
- **Toda recusa do `Configure` loga em `Warning` o nome recebido** (em texto e os primeiros bytes), o tamanho do buffer e o codec da
  inicialização, para a próxima rodada dizer o que falta.
- Codec que não temos (por exemplo HEVC, se aparecer): recusa explícita com log, não sucesso falso.
- Teste do que for puro (leitura do nome: com e sem preenchimento, sinônimos, nome desconhecido); mutação que volte a exigir tamanho exato
  derruba. **Windows:** Mario Tennis e Kirby passam do vídeo, ou o log diz o nome recusado.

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

### V1.3 Relato: delta do V1-B1, todo erro do `Configure` loga (codador, 2026-11-09; `bfcb7f4`, base `b4bdb68`)

- **Forma:** o `Configure` termina num **único ponto de saída de erro**: `if (!result.IsSuccess())` (antes de montar a resposta) chama `LOG_WARNING` com `FormatConfigureFailure`
  (puro, em `native_video_codec_name.h`): `result=0x…, reason: …; initialization: …; buffer: <nome, head, N bytes>` **ou** `buffer: not read (<por quê>)`. Cada ramo só
  atribui o motivo. Os dois avisos antigos (ramo adiado e ramo sem adiamento) saíram, para não haver duplicata. Resultados e caminhos de sucesso, aceitação do nome,
  decodificador, EOS e VIC: intocados.
- **Ramos de erro, um por um (conferidos por leitura):** pedido inválido → `ResultInvalidCombination`, motivo "request packet is not a valid configuration", buffer "not read" (o pacote foi
  recusado antes); estado → `ResultInvalidState`, "already configured" ou "not initialized", buffer "not read" (não se força a leitura); nome não decodificável →
  `ResultNotImplemented`, "codec name not supported by this decoder"; nome VP9/AV1 aceito mas o decodificador não abriu (ramo adiado) → mesmo resultado, "selected by name but the decoder failed to open";
  AV1 inicializado direto com nome recusado → "the name does not select the decoder this was initialized with" (**agora com a inicialização**, que faltava); `input_capacity` acima da
  transfer memory → `ResultInvalidSize` (**antes sem log**); evento de submissão não criado → `ResultOutOfResource` (**antes sem log**). A inicialização vem de `DescribeInitialization()`:
  adiada (codec/formatos), AV1 libgav1, AV1 FFmpeg, VP9, H.264 ou "none".
- **Teste:** `[native-video-name]` agora **9 casos / 59 asserções** por rodada (4 novos: campos, "not read" com motivo, hexadecimal completo do resultado, buffer vazio),
  `sh tools/native-video-name-harness/run.sh`: `-O2` e ASan+UBSan, ordem declarada e sementes 11, 12, saída 0. `configure_exit_check.py` (estrutural, roda no `run.sh`) exige uma
  chamada guardada antes da resposta, nenhum `return` no corpo e um único `LOG_WARNING`.
- **Mutações:** `mutants.py`: controle 0/9; **18/18 derrubadas por asserção** (as 8 do V1.1 e 10 novas: resultado, motivo, inicialização, buffer, tamanho, "not read" calado ou sem motivo, zero à
  esquerda e truncamento do hexadecimal, buffer vazio tratado como ausente). Do `configure_exit_check.py`: 4/4 (tirar a chamada, tirar a guarda, `return` antecipado, segundo `LOG_WARNING`).
- **Limite declarado:** a **seleção** do motivo em cada ramo do `Configure` (o `.cpp` não compila na nuvem) fica garantida por leitura e pela checagem estrutural, não por execução.
- **msvc-check** (`run.sh b4bdb68`): `msvc-check: 3 file(s): 2 checked, 0 partial, 1 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)`
  (`native_video_decoder.cpp`: falta `libavcodec`).
- **Windows:** build; `tests.exe "[native-video-name]"`; um `Configure` recusado deve produzir uma linha `native video Configure failed: …` com o nome real.

### V1.4 Parecer do delta V1-B1 (revisor, 2026-11-09)

**`bfcb7f4` aprovado; V1-B1 encerrado, sem [B] novo no delta.** Base `b4bdb68`, relato
`f5751a6`/V1.3; leitura sobre `acbbe0e`. Conferidos somente o bloqueante de V1.2 e o delta tocado.
Os arquivos da correção não mudaram depois do relato. O aceite do parser de V1.2 permanece.

**Evidência por leitura** em `src/core/hle/service/am/service/native_video_decoder.cpp`:
`Configure:1047-1137` conserva uma resposta final, sem retorno antecipado; qualquer Result de
erro alcança o único `LOG_WARNING` em `:1128-1132`. Pacote inválido e estado recusado indicam
explicitamente que o buffer não foi lido; ReadBuffer continua restrito ao mesmo ramo válido.
Nome recusado, falha de abrir o decoder adiado, capacidade excedida e evento não criado mantêm
seus resultados e recebem motivos correspondentes. `DescribeInitialization:237-245` inclui
codec/formatos adiados, AV1 libgav1/FFmpeg, VP9, H.264 ou ausência de inicialização, inclusive na
recusa de nome sem adiamento que motivou B1. O nome/head/tamanho vêm do buffer efetivamente lido;
span e string_views são usados enquanto seus dados locais estão vivos. Remover os dois avisos
anteriores evita duplicação. Não há alteração de aceitação do nome, abertura/seleção de codec,
configuração, resposta, EOS, VIC ou comportamento de sucesso.

**Testes e limites.** `FormatConfigureFailure`, no header real, é usado pela chamada de produção;
os quatro casos novos conferem campos, ausência de leitura com motivo, resultado hexadecimal e
buffer vazio presente. As mutações novas retiram esses campos ou os corrompem; continuam usando
o executor por asserção. Contagens/execuções de V1.3 conferem com a linha de `bfcb7f4` no
validation-log, sem reexecução nesta revisão. A checagem estrutural exige formato textual e ordem
das chamadas, não prova fluxo de controle C++ nem a seleção correta de motivos; esta última foi
conferida diretamente em cada ramo acima. Não atribuo ao script execução integrada do serviço.

Nenhuma suspeita exigiu repetir harness, mutações, sanitizers ou msvc-check. Não fiz sondas de
memória, build, MSVC, jogo ou A/B. `git diff --check` limpo. O cpp do serviço segue não compilado
na nuvem (libavcodec ausente no contexto do checker); o aceite não substitui o build Windows nem
uma linha real de recusa no log. Gates de vídeo/jogos de V1.1/V1.3 permanecem, com o prefixo atual
`native video Configure failed:`. As lacunas documentadas em V1.2 são encerradas por este delta.

**V1.3 correção (`2a836bf`, achada pelo build do usuário no MSVC):** `Configure` declarava `mime` como `std::vector<u8>` e atribuía o `std::span<const u8>` de `ReadBuffer()` (erro C2679,
`native_video_decoder.cpp:1062`). Agora é `std::span<const u8> mime`, como antes do V1-B1. Erro meu de tipo, não do desenho; a nuvem não compila esse arquivo (falta `libavcodec`), por isso o
relato V1.3 ("conferido por leitura") não o pegou. Conferido só um trecho equivalente com `g++ -fsyntax-only` (atribuição do span, `optional<span>` e o ternário) e o
`configure_exit_check.py`; a compilação real continua sendo a do Windows.

## 6. Decodificação AV1 (O0.12, O1e, O1g)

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

### O1e. Pedido: decodificador AV1 do vídeo de abertura (planejador, 2026-11-08; classe localizada, com A/B)

O log já imprime o tempo por quadro (`Native video 1920x1080: ... decode N ms`, a cada 60 quadros); é a métrica do A/B.
1. Ler `DecodeAv1`, `DecodeWorker` e `libgav1::DecoderSettings` **da versão vendida** (as opções existentes, `threads`,
   se há modo de quadros em paralelo e o que ele exige; não há fonte do libgav1 na árvore da nuvem, então a leitura é do
   cabeçalho que o build do usuário usa, `externals/libgav1`).
2. Chave temporária (AGENTS 4/5.7) que escolhe `settings.threads` (hoje 4) e, se existir, o modo de quadros em paralelo, só
   na inicialização do decodificador, com a configuração efetiva escrita no log na mesma linha de abertura do decodificador;
   registrada em `docs/env-switches.md` com destino (apagar depois do A/B). Padrão inalterado.
3. Nada de mudar o padrão sem A/B medido (AGENTS 4): o coder entrega a chave e o roteiro; o usuário roda 3 configurações
   alternadas (padrão, 8 threads, modo paralelo se houver) na mesma cena e o planejador compara "decode ms" por janela e o FrameStats.
4. **Não fazer:** mexer em `MaximumDecodedAhead`, no caminho H.264/VP9 ou no convertedor; parar e reportar se a decodificação
   rodar na thread do convidado de um jeito que a chave não alcance.

### O1g. Proposta: AV1 pelo FFmpeg com dav1d (e hardware opcional), como nos forks

Classe localizada, com A/B de "decode ms" e do FrameStats no vídeo de abertura do Ocarina, mais o Bananza (que também
toca vídeo). Partes: pacote FFmpeg com AV1 (porte do bloco de build do Eglantine: pacote independente, só o decodificador
de vídeo o usa, cabe na exceção de porte em bloco do AGENTS 4), e o decodificador AV1 do serviço nativo usando o FFmpeg em
vez do libgav1, com o libgav1 como alternativa por chave declarada até o A/B decidir. **Aprovado pelo usuário
(2026-11-08), para um segundo codador em paralelo com o S9.**

### O1g.0 Pedido (planejador, 2026-11-08; classe localizada, com A/B)

**Fatos (verificado):** o AV1 do serviço nativo decodifica com libgav1 no worker (`native_video_decoder.cpp:339-391`,
`DecodeAv1`/`DecodeWorker`, `settings.threads = 4` em `:998-999,1136-1137`); o FFmpeg local só tem h264/vp8/vp9
(`externals/ffmpeg/CMakeLists.txt:268-270`) e o pacote `ffmpeg-ci` (`:181`). Os invólucros do FFmpeg já existem
(`video_core/host1x/ffmpeg.h`: `Decoder`, `DecoderContext`, `HardwareContext`). Referência: Eglantine `78743f3`
(`video_core/host1x/nx2_video_decoder.cpp`, `externals/ffmpeg/CMakeLists.txt:181-188`, `cpmfile.json` `ffmpeg-ci-av1` e
`ffmpeg-ci-av1-mingw`).

1. **Pacote FFmpeg com AV1:** porte em bloco do trecho de build do Eglantine (pacote `Takoroka/ffmpeg-av1` `9.0.2-av1-1`,
   escolhido para MSVC/Linux amd64; os outros alvos ficam no `ffmpeg-ci`), citando a origem. Conferir que h264/vp8/vp9 e o
   `HardwareContext` continuam disponíveis no pacote novo (o FE e o Bananza usam o caminho h264/VIC).
2. **Decodificador AV1 pelo FFmpeg** no serviço nativo, adaptando o `nx2_video_decoder.cpp` de referência à nossa
   interface (`DecodeAv1` devolve um `DecodedFrame` para o conversor existente): software (dav1d) por padrão desse
   caminho, hardware quando `nvdec_emulation = Gpu` (como nos forks). Atenção ao comentário de lá sobre o `swscale` do FFmpeg
   6.1 zerar a crominância numa cópia NV12→NV12.
3. **Chave temporária** `EDEN_NX2_AV1_DECODER=gav1|ffmpeg` (AGENTS 4/5.7), lida na abertura do decodificador, escrita no
   log na mesma linha de abertura, registrada em `docs/env-switches.md` com destino (apagar depois do A/B). **Padrão
   inalterado (`gav1`)** até o A/B; o A/B decide se o padrão vira `ffmpeg`.
4. **Nada falha em silêncio:** decodificador ausente no pacote, falha de abertura ou de hardware vira linha de log e cai
   no libgav1 de forma visível, nunca tela preta silenciosa. **Esclarecimento (planejador, 2026-11-08, pergunta do
   codador):** o fallback automático vale **só na abertura** do backend. Uma falha de decodificação depois de já ter
   decodificado parte do vídeo não troca de decodificador (o libgav1 novo não teria os quadros de referência): vira erro
   explícito pelo caminho de erro de decodificação que já existe (`decode_error`), com linha de log, sem continuar com
   referências vazias. Retomar num próximo quadro-chave fica fora deste item.
5. **Nuvem:** o que der para compilar (o pacote é baixado no build; se a rede da sessão não deixar, declarar). Testes do
   que for puro (conversão de formato, se houver lógica nova).
6. **Não fazer:** mexer no tradutor de shaders, no `aud:u`, no caminho h264/VP9 do VIC, ou no `MaximumDecodedAhead`; editar
   `native-shader-gaps.md` (o outro codador está nele). Relato em O1g.1 neste arquivo; linha no `validation-log.md` com
   `git pull --rebase` antes do push (dois codadores no `dev`).

**Validação no Windows:** build; vídeo de abertura do Ocarina e o vídeo do Bananza com estatística ligada, em três
configurações alternadas: `gav1`, `ffmpeg` com `nvdec_emulation = Cpu`, `ffmpeg` com `Gpu`. Comparar o "decode ms" por
janela de 60 quadros, o FrameStats (p99, 1% low) e a imagem do vídeo (cores e crominância).

### O1g.1 Entrega (codador, 2026-11-08)

**Commits:** pacote `5849f24`; backend/integração/chave `1f9ee8c`; testes `c364262`. Contrato O1g.0 de `97608db` com
fallback fechado em `718a07e`. Referência Eglantine `78743f3`, lida num clone esparso em rascunho; adaptação própria do
backend, **porte em bloco da seleção de pacote** com origem no comentário/commit. MSVC/Linux amd64 usam
`Takoroka/ffmpeg-av1` `9.0.2-av1-1`; outros alvos mantêm o pacote anterior (a entrada MinGW foi lida, não portada,
conforme o recorte de O1g.0). Padrão **gav1** intacto.

**Encaixe:** `EDEN_NX2_AV1_DECODER=gav1|ffmpeg`, só na abertura, registrada em `env-switches.md`, com destino de remoção
após o A/B. Configuração inválida gera erro e abre gav1; ausência/open/hardware indisponível gera aviso e fallback
visível. A linha `Native AV1 opened` identifica requested/effective, Cpu/Gpu, decoder e threads do gav1. Falha depois
da abertura **não** troca de backend: log e Result alimentam o `decode_error` existente. Não há retomada em keyframe.

`NativeAv1Decoder` usa dav1d no modo CPU; no modo GPU exige um decoder AV1 que anuncie hardware e um dispositivo
aberto, sem fallback silencioso para software. Usa as APIs FFmpeg diretamente para distinguir EAGAIN/EOF/erro e
preservar `opaque_ref` na transferência GPU; o wrapper compartilhado `ReceiveFrame` não separa esses desfechos e sua
cópia GPU perde propriedades. Por isso ele e o caminho H.264/VP9 do VIC ficaram intocados. O novo adaptador entrega
os três planos Y/Cb/Cr já esperados pelo `DecodedFrame`: copia YUV420 e desentrelaça NV12 sem swscale (evita a perda
de crominância comentada na referência). Tags de cor, identidade e timestamp são preservados; formatos sem suporte
são erro. Converter/PumpOutput, dono das threads, `MaximumDecodedAhead` e `aud:u` não foram modificados. Alocação e
reset continuam no dono existente, com worker parado/join ou após Quiesce. O padrão gav1 acrescenta leitura da chave
na abertura e uma escolha de ponteiro por DecodeAv1; não se declara custo zero.

**Verificado na nuvem:** objetos completos GCC de `native_av1_decoder.cpp`, `native_video_decoder.cpp` e do wrapper
`host1x/ffmpeg.cpp` inalterado, com headers reais (gav1 da revisão vendida). Backend FFmpeg ligado/executado com o
pacote real. Harness `-O2`/ASan+UBSan, seeds 1/11/12: **6 casos/227 asserções ×6**; **8/8 mutações** por asserção,
controle **0/6** e executor **10/10 em cada um de três grupos**; sonda separada que oculta o decoder VIC derruba
o caso de compatibilidade por REQUIRE, sem crash; diff check limpo. Vídeo real sintético de três quadros:
bytes Y/Cb/Cr, metadados, EOS, reset e erro; adaptador com padding/stride negativo/dimensões ímpares. Detalhes, casos
por mutação, comandos, checksums e limites em `history/coder-o1g-validation.md`. apt-get não teve permissão de dpkg;
foram usadas dependências locais. **Nenhum download FFmpeg foi bloqueado**; Linux/Windows e checksums baixaram.

**Limitação importante do pacote pedido:** Linux enumera AV1 **só libdav1d**, sem hw config AV1. H264/VP8/VP9 e seus
hw configs permanecem. No archive Windows há dav1d e os decoders/NVDEC H264/VP8/VP9, mas não encontrei decoder/hwaccel
AV1 de hardware. Portanto, com esse pacote, `ffmpeg + Gpu` deve registrar hardware indisponível e **effective=gav1**;
isso valida fallback, **não mede AV1/GPU**. Não mudei a versão do pacote fora do pedido. Confirmar em MSVC; se o log
não mostrar decoder hardware efetivo, o terceiro braço depende de um pacote com AV1 hardware, em outro pedido.

**Windows pendente:** link/build MSVC e `tests.exe "[native-av1]"`; IPC/serviço/worker reais, conversor existente com os
planos novos, Flush/Stop/reabrir vídeo e encerrar emulação, Ocarina/Bananza e regressão do vídeo H264/VIC do FE. Não
reconstruí FFmpeg nem liguei o emulador na nuvem; não rodei GPU, jogos ou A/B; libs do pacote não foram instrumentadas,
LSan desligado. Não se afirma ganho de tempo, nem correção da metade preta (a investigação dos shaders é separada).

**Roteiro A/B no mesmo build/hash, com `EDEN_BACK_THREAD_STATS=1` e demais chaves idênticas:**

| Configuração | Chave | NVDEC | Linha efetiva esperada |
| --- | --- | --- | --- |
| A | `EDEN_NX2_AV1_DECODER=gav1` | CPU | `effective=gav1`, threads=4 |
| B | `EDEN_NX2_AV1_DECODER=ffmpeg` | CPU | `effective=ffmpeg`, libdav1d software |
| C | `EDEN_NX2_AV1_DECODER=ffmpeg` | GPU | `effective=ffmpeg`, decoder `hardware:...`; com o pacote atual, esperar fallback gav1 |

1. Reiniciar o processo por configuração. Rodar o mesmo trecho do vídeo de abertura do Ocarina e do vídeo do Bananza;
   manter cena, resolução, precisão e EOS_RELEASE_NOW iguais. Conferir a abertura efetiva no log antes de medir.
2. C com fallback não conta como braço GPU: guardar o log do fallback e comparar só A/B. Se hardware efetivo existir,
   alternar A/B/C/C/B/A; senão A/B/B/A. Mesma janela do vídeo, descartando a primeira janela de 60 quadros de aquecimento.
3. Comparar as cinco janelas seguintes de `Native video ... decode ... ms` (60 quadros cada), p99 e 1% low do
   FrameStats/CSV na mesma cena; se o clipe for curto, declarar quantas janelas existem. Registrar variação entre
   repetições; melhora da média sem cauda/imagem correta não decide padrão.
4. Conferir cores, crominância, imagem inteira, fim/reinício do vídeo, Flush/Stop e fechamento da emulação. Preservar
   `.info`, logs e CSV em `logs -Pack`, com configuração efetiva e hash. O A/B decide o padrão; até lá permanece gav1.

## 7. VIC e apresentação: achados do revisor (2026-11-09)

Citados nos outros docs como **VIC-B1 a VIC-B8** e **VIC-D1**. Estado de todos: `aberto` (nenhum tem pedido).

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

### Palpite comum a VIC-B1 a VIC-B8 (planejador, 2026-11-09; leitura rápida do código sobre `d94477a`, **hipótese**, nada rodado)

- **Palpite:** falta uma validação única de geometria. Cada função confia em altura par, pitch múltiplo de 64 B e croma do
  tamanho certo; `SwizzleSurface` anda de duas em duas linhas e copia `src_line[x + in_stride]` sem checar que a segunda existe.
- **Rápido:** guardas no topo de `SwizzleSurface`, da escrita NV12, do `Blend` e do Bob que mandam o caso fora do contrato para
  o caminho genérico (`SwizzleImpl` de `textures/decoders.cpp`) ou recusam, com uma linha de log limitada. Cobre B1, B2, B3 e B5.
- **Elegante:** um tipo de superfície descrita (largura, altura, pitch e tamanho por plano) validado uma vez na entrada; as
  conversões só recebem esse tipo. Para B6 e B7, a recriação do staging em `present/layer.cpp` decide pelo tamanho calculado
  (`CalculateBufferSize`), não por largura, altura e formato, e o desswizzle recebe o pitch físico separado da largura visível.
