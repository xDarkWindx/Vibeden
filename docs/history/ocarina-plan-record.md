# Registro do plano do Ocarina (seções movidas de `ocarina-plan.md`)

Seções datadas que saíram de `docs/ocarina-plan.md` na consolidação de 2026-11-09, **sem mudança de texto e com os mesmos
rótulos** (O0.x, O1, O1.1, O1h). Uma citação antiga a `ocarina-plan.md` O0.1 a O0.11, O0.13 a O0.13.8, O1, O1.1 ou O1h vale
aqui. O que cada fio concluiu está resumido em `ocarina-plan.md`, seção "Estado por assunto"; este arquivo é a evidência e o
raciocínio da época, inclusive as hipóteses que caíram. Só consulta.

## O0.1 Rodada de evidência (usuário roda, planejador analisa; 2026-11-08)

Build `fe77932` (log `eden_log.txt` avulso, sem zip; perfil sem estatística). O Ocarina (`0400486024DEC000`, firmware
sintetizado 23.0.0) carrega, abre os canais da GPU, inicia o split e, aos **8,35 s**, chama
`SetTerminateResult(0xf001)` (`application_functions.cpp:211`) e entra em `Userspace PANIC` (`svc_exception.cpp:56`);
a tela fica em "launching" até o usuário fechar aos 50 s. Nenhum quadro, nenhuma rejeição de shader ou QMD: o jogo
aborta antes de desenhar.

**Leitura (verificado o código, hipótese a causa):** `0xF001` é `ResultInvalidEnumValue` do kernel
(`svc_results.h:33`, módulo 1, descrição 120), exatamente o que `WaitForAddress` devolve para o tipo 3
(`svc_address_arbiter.cpp:30-39,52`). Outras SVCs também podem devolver esse resultado (`svc_info`, `svc_process`,
`svc_activity`, `svc_code_memory`, `svc_device_address_space`, `svc_resource_limit`), e o log não registra a SVC (o
`LOG_TRACE` de `WaitForAddress` está abaixo do nível). Junto com o relato externo, o K1 é a causa mais provável.
**O que derrubaria:** com o K1 implementado, o mesmo `0xf001` no mesmo ponto. Para separar antes, uma rodada com
`Kernel_SVC:Trace` no `log_filter` mostraria a última SVC que falhou (opcional; o K1 é pequeno e vale de qualquer jeito).

## O0.2 Segunda rodada, com o K1 (usuário roda, planejador analisa; 2026-11-08)

Build `a906265` (inclui o K1 `a140e7d`); log `eden_log.txt` avulso. **O K1 tirou o bloqueio**: não há mais
`SetTerminateResult(0xf001)` nem `Userspace PANIC`; o jogo passa do ponto dos 8,35 s, abre o áudio (24,06 s), o save
(`OpenSaveDataFileSystem`, 24,40 s) e, aos **26,93 s**, pede o serviço `auddmg:u`, que não existe
(`sm.cpp:107`: `Server is not registered`) e fica esperando (`sm.cpp:190`) até ser fechado aos 44 s. Isso apoia a
hipótese do K1 (O1.2, item 6). Nenhum quadro ainda.

**Próximo passo (mecânico, `dca637e`):** registrar `auddmg:u` vazio em `service/audio/audio.cpp`; cada comando cai em
`ReportUnimplementedFunction` (`service/service.cpp:70-110`), que registra o número do comando. O nome não aparece no
código nem numa busca rápida (provavelmente serviço novo do Switch 2); a próxima rodada mostra quais comandos o jogo
chama, e aí cada um vira item com semântica conhecida, sem resposta inventada.

**Notas do log:** o filtro `Kernel_SVC:Trace` foi recusado (`logging.cpp:134`): a classe no filtro se escreve com ponto,
`Kernel.SVC:Trace`. O `LoadDir` aponta para `E:/EmuRoms/Emuladores/eden-fefw/user/load` (instalação antiga) enquanto o
cache de pipelines está em `Vibeden\user`: conferir se é intencional.

## O0.3 Terceira rodada, com o O1c (usuário roda, planejador analisa; 2026-11-08)

Build `7c6b6b5` (O1c); log avulso. **O Ocarina roda**: depois do carregamento (o primeiro relatório tem uma espera de
7,7 s), 55–60 FPS com mediana de 16,7 ms, mas o usuário vê pequenas congeladas a cada segundo, e o FrameStats confirma:
quadro máximo de 66–170 ms e 1% low de 6–15 FPS em todas as janelas depois de 37 s.

**Achados:**
- **Shader de compute rejeitado ~500 vezes por segundo:** `0x8a5` não traduzido, 26.624 rejeições e dispatches pulados
  (`native-shader-gaps.md` S3). A repetição por dispatch é a hipótese forte para as congeladas (S4). Um efeito também
  some (o dispatch é pulado).
- `IGeneralService` (nifm) comando 101 sem handler aos 10,25 s (`service.cpp:102`); o jogo seguiu. Fica anotado.
- O `Userspace PANIC` do fim é do encerramento (`ForceStop` aos 73,52 s), como nos outros jogos.
- O filtro `Kernel_SVC:Trace` continua no `log_filter` e é recusado: tirar, ou trocar por `Kernel.SVC:Trace`.
- Nada sobre os serviços de áudio novos com comando desconhecido; **o áudio toca** (confirmado pelo usuário).

## O0.4 Quarta rodada, com S3/S4: tela preta (usuário roda, planejador analisa; 2026-11-08)

Build `9657d6d` (S3 `f58d273`, S4 `4b3aba0`); log avulso **que termina aos 20,67 s sem encerramento** (sem `ForceStop`,
imagens ainda sendo enfileiradas): ou foi copiado com o jogo aberto, ou o processo travou. Não dá para concluir com ele.

- **S3 fez efeito:** nenhum `0x8a5`; os mesmos shaders agora param mais adiante, em `0x4a4` (forma uniforme com
  imediato, offsets 0x2830, 0x3ec0, 0x4330) e em `native register shadowing mode` (`0x296cac7500`, offset 0x60). Três
  shaders que antes eram rejeitados (offsets 0x410, 0x5a0, 0xa00) **agora rodam**. O memo de S4 registra 4 rejeições.
- **Suspeita principal para a tela preta (hipótese):** um dos shaders que passou a rodar com S3 é traduzido errado (por
  exemplo o banco uniforme estendido, UR16+, que S3.1 declarou não coberto pelo teste). Antes, pulado, o efeito sumia;
  agora, rodando errado, pode estragar a imagem inteira.
- O vídeo de abertura começa a ser inicializado aos 19,21 s (na rodada anterior, os quadros de vídeo só saíram 9 s
  depois da inicialização); o log acaba antes disso, então a tela preta pode também ser só esse intervalo.

**Para separar:** uma rodada completa (fechar pelo menu, zip do `logs -Pack`) e, se ficar preta, o mesmo trecho no braço
`Pai` em `fec2741` (mesma produção da rodada O0.3, que mostrava imagem). Imagem no Pai e preta no Main aponta para S3.

## O0.5 Quinta rodada (usuário, 2026-11-08)

Mesmo build `9657d6d`, rodada completa: **abriu com imagem** (a tela preta de O0.4 foi intermitente, sem causa
identificada; fica anotada). As congeladas continuam (S5). O revisor está sem cota por ~2 h; as revisões de O1c, S3/S4
e 7.5.11 ficam para depois, juntas.

## O0.6 Sexta rodada, com S3 e S5 (usuário roda, planejador analisa; 2026-11-08)

Build `91e913a` (S3 `f58d273`, S5 `1ea4676`/`17f8e3f`), duas sessões (zip `vibeden-logs-20261108-154825`, log `154647`,
dois CSVs de quadros). Captura do usuário: abertura do Ocarina com o título, **metade de cima do vídeo preta**, 42 FPS na barra.

**Achados (verificados no log):**
- **S5 fez efeito no que dependia dele:** nenhuma rejeição `0x4a4`, nenhum `0x8a5`. Sobrou **uma** família: `native register
  shadowing mode` na palavra `98ce7810 00000020 07ffe0ff 044fe200` (instrução 0x60), em dois shaders (`0x296c8c7500` na
  sessão 1, 38 linhas; `0x296c0c7500` na sessão 2). Dispatches pulados: **6.144** (era 21.504 em `9657d6d`, 26.624 em `7c6b6b5`).
- **Por que ainda falha (verificado por leitura):** `PrepareRegisterPressure` (`register_pressure.h`) só conhece uma lista de
  opcodes; `0x810` (IADD3 com imediato) não está nela, então a cópia de sombra "não é válida" e a tradução é recusada
  (`lower_to_maxwell.h`, `if (!pressure.valid) return fail(..., "native register shadowing mode")`). O S5 só moveu a fronteira;
  o shader nomeia um uniforme estendido baixo o bastante para que R206 caia dentro da reserva, o que eu não tinha como saber.
- **Metade preta (hipótese forte):** a rejeição do shader começa 0,2 s depois da inicialização do decodificador de vídeo
  (21,03 s e 21,2 s na sessão 1), isto é, é um passe do caminho do vídeo. Com S3/S5 os outros passes agora rodam (metade de
  baixo aparece) e o que falta é o que continua pulado. Em `fec2741` (antes de S3) o usuário via imagem inteira (O0.4/O0.5);
  falta confirmar com o braço `Pai` se a metade de cima já faltava lá (só assim se separa de um shader novo traduzido errado).
- **As congeladas não vêm das rejeições (S4 retirada):** na sessão 2 os atrasos começam em 15,5 s e a primeira rejeição é
  em 26,3 s; com 21.504, 26.624 ou 6.144 dispatches pulados o p99 fica igual (83–117 ms); a thread de trás fica 14% ocupada
  e o worker Vulkan 4%, e a frente espera o jogo 78–82% do tempo (`822183 us/s`): o gargalo está no lado do convidado.
- **Decodificação AV1 do vídeo (`native_video_decoder.cpp`, libgav1, 4 threads, 2 quadros à frente):** o tempo de decodificação
  por quadro, média de 60 quadros, sobe de 2,2 ms para **15–29 ms** em ciclos, acima do orçamento de 16,7 ms; em 5 s de
  janela, atraso acumulado 203 ms (decodificação 3,3), 1127 (6,4), 1644 (11,1), 1206 (25,1), 528 (22,7). A correlação é
  moderada e a média esconde cauda (quadros-chave): **hipótese**, não conclusão. É a única medida do log que cresce com os atrasos.
- O áudio novo continua sem comando desconhecido (`CreateStream`/`OpenStream` das duas streams de entrada mono; nenhum
  `AttachStream` ainda). `Kernel_SVC:Trace` continua no `log_filter` e é recusado; o `IGeneralService` 101 continua sem handler.

**Decisão:** dois pedidos ao codador, nesta ordem: **S6** (sombra do `IADD3` imediato, `native-shader-gaps.md`) e **O1e** (A/B de
threads do libgav1, abaixo). O que derrubaria a hipótese da metade preta: depois do S6, nenhum `native register shadowing mode`
no log e a metade de cima continuar preta (aí é shader traduzido errado, e se investiga o shader, não a rejeição).

## O0.7 Regressão do S5: artefato roxo e metade do vídeo preta (usuário relata; planejador, 2026-11-08)

O usuário: antes de `91e913a` a abertura saía normal (com as pequenas travadas); em `91e913a` aparece um artefato roxo gigante
ao iniciar e a metade de cima do vídeo fica preta. A regressão é do S5 (`9657d6d` abria com imagem, O0.5).

**Causa (verificada por leitura de `operand()` em `lower_to_maxwell.h` e pela tabela ISA; grau: verificado no código, sem
imagem do Windows):** erro meu no S5, não da referência. O `0x4a4` foi mandado para o `0x824` (imediato como multiplicador),
mas a forma `0x4` leva o imediato no **somando** e o multiplicador no registrador dos bits 64–71, como o `0x424` (o
`IMAD.MOV` é `RZ*RZ+imm`). Os 3 shaders que passaram a rodar calculavam `UR4*0x3c00+URc` em vez de `UR4*URc+0x3c00`. O teste
do S5 tinha a mesma fórmula errada, então passou. Correção: `0x4a4 → 0x424`, teste reescrito com a fórmula certa e duas
mutações que a distinguem do `0x824` (ver `native-shader-gaps.md` S5.1, retirada).

**O que derrubaria esta conclusão:** a rodada com a correção ainda mostrar o roxo. Aí o próximo suspeito é a fronteira da
reserva (`17f8e3f`): o bisect é testar `1ea4676` (só o `0x4a4`) contra `17f8e3f`.

**S6 (sombra do `IADD3` imediato) continua válido e independente:** a rejeição de `0x810` aparece também em `91e913a`; ela
pode explicar parte da metade preta (um passe do vídeo pulado), por isso a rodada seguinte deve separar os dois efeitos.

## O0.8 Metade de cima do vídeo preta depois da correção do `0x4a4`: hipóteses para o revisor (planejador, 2026-11-08; sem correção)

O usuário relata que, com a correção `26fa6b2`, a metade de cima do vídeo **continua preta** (o commit exato do build testado vem
no `.info` do próximo log; **a confirmar**), que o jogo rodava bem logo depois do áudio (`7c6b6b5`) e que a mudança veio com as
instruções de compute implementadas de uma vez (S3, S5). **Este bloco só formula hipóteses; nada foi alterado.**

### Fatos do log (verificados em `7c6b6b5`, `9657d6d`, `91e913a`; mesmos 7 shaders de compute, endereços `0x296c4b…4f`)

| Build | O que o Ocarina mostrou | Shaders de compute rejeitados (offset da primeira instrução recusada) |
| --- | --- | --- |
| `7c6b6b5` (áudio) | imagem normal | **os 7**: `4bd700`@0x50, `4c2f00`@0x50, `4c7500`@0x40, `4d2d00`@0x5a0, `4dda00`@0xa0, `4e2400`@0xa00, `4f3200`@0x410 (todos `0x8a5`) |
| `9657d6d` (S3) | imagem normal (O0.5; a preta de O0.4 foi intermitente) | **4**: `4bd700`@0x4330, `4c2f00`@0x2830, `4dda00`@0x3ec0 (`0x4a4`) e `4c7500`@0x60 (sombra). `4d2d00`, `4e2400`, `4f3200` **rodam** |
| `91e913a` (S5) | metade de cima preta, roxo (este, pelo `0x4a4` errado, já corrigido) | **1**: `…c7500`@0x60 (sombra). Os outros 6 rodam |

Duas conclusões que **corrigem** o que escrevi em O0.6: (1) o shader `c7500` (`IADD3` imediato, S6) já era rejeitado, no mesmo
offset, no build que abria normal; ele **não** é o que mudou, então S6 sozinho é improvável como causa da metade preta (era só
a hipótese mais à mão). (2) Entre o último build bom (`9657d6d`) e o atual mudaram duas coisas, e só duas: o **trecho depois do
`0x4a4`** em `bd700`, `c2f00` e `dda00` passou a ser traduzido e executado, e a **fronteira da reserva** (`17f8e3f`).
Excluído pelo log de `91e913a`: nenhuma linha `native uniform bank register` (a nova passada nunca foi necessária), nenhuma
rejeição de shader gráfico, nenhum `scratch registers`; o decodificador de vídeo tem os mesmos tempos nos três builds.

### Hipóteses (da mais provável para a menos), cada uma com o que a derrubaria

- **H1, instruções nunca executadas antes (hipótese principal).** A tradução para na primeira instrução recusada; tudo que vem
  depois nunca foi traduzido num jogo real. Em `bd700` (depois de 0x4330), `c2f00` (depois de 0x2830) e `dda00` (depois de 0x3ec0)
  há instruções (de tamanho desconhecido) que só passaram por testes sintéticos. O erro do `0x4a4` foi desta classe (teste com a
  fórmula errada). Pode ser outra forma uniforme, um modo de `IMAD`/`IADD3`/`LEA`/atômico mal decodificado, ou a mesma confusão
  de forma `0x4`/`0x8` (imediato no somando contra no multiplicador) em outro opcode. *Derruba:* se os três shaders, executados
  sozinhos (um de cada vez recusado), não mudarem a imagem. *Como separar:* diagnóstico por endereço de shader (pular um
  shader específico) ou histograma de opcodes traduzidos por shader no log (revisor decide se vale o custo).
- **H2, a fronteira da reserva (`17f8e3f`) mudou a alocação.** Só afeta programas que nomeiam um uniforme estendido, mas esses
  incluem os shaders do vídeo. Pontos a ler: `PrepareRegisterPressure` (`register_pressure.h`) pega o quarteto livre mais alto
  **abaixo** de `reserved`, que agora é mais alto (R200–R212 em vez de R164); a validade do conjunto `used`, as cópias de ida e
  volta (`NativeRegisterCopy`) e a ordem com a marcação do banco (`uses_uniform_bank`) assumem alguma coisa sobre a posição do
  banco que o teste de gather mudado (R168→R182) já mostrou ser diferente. *Derruba:* a mesma cena com o commit do S5 sem
  `17f8e3f` (só o `0x4a4` correto) continuar com a metade preta.
- **H3, cadeia de passes parcialmente executada.** Os 7 shaders são uma família (endereços vizinhos, `0x8a5`/`0x4a4` com a
  mesma constante `0x88888889` e `0x3c00`; 1920x1080 é múltiplo de 15 nos dois eixos, o que torna plausível uma divisão por 15
  de coordenadas de bloco). Com todos pulados a imagem era a normal (o resultado deles não aparecia); com 3 de 7 também; com 6
  de 7, não. Pode ser que um passe que roda agora leia um buffer que um passe ainda pulado (`c7500`) devia ter escrito (lixo
  ou zero). Contra: `9657d6d` também rodava só 3 de 7 e estava normal. *Derruba:* a imagem normal com `c7500` rodando (precisa
  do S6) e ainda assim a metade preta.
- **H4, coerência compute→gráfico.** Mais dispatches agora escrevem imagem ou armazenamento que o desenho do vídeo amostra; uma
  barreira, invalidação ou marcação de modificação (`BeginStorageBatch`/`FlushStorageWrites` em `vk_rasterizer.cpp`, cache de
  texturas) que nunca foi exercida por esses passes pode deixar a metade antiga. O formato "metade de cima" é compatível com
  linhas de um dispatch que não chegam. *Derruba:* o mesmo padrão com um deles rejeitado de propósito se a imagem mudar
  de forma incompatível com coerência (por exemplo, a metade preta mudar de posição).
- **H5, o `0x8a5` (S3) a rodar certo só nos testes.** Rodava em `9657d6d` (os shaders `4d2d00`, `4e2400`, `4f3200`) com abertura
  normal, mas "normal" não prova o valor do produto alto; só o teste aritmético o cobre, com a convenção de bit 73 e imediato
  sem sinal por inferência. Baixa. *Derruba:* qualquer evidência de hardware (outro jogo com o mesmo opcode) ou o braço `Pai`.
- **H6, controle: o decodificador de vídeo.** Escreve a imagem em memória do convidado (`convert+swizzle 0.0`, `write 0.0`).
  Não mudou nos três builds, mas uma altura de piscina (`pool_height`) ou o caminho em faixas
  (`ConversionThreads`, `native_video_decoder.cpp`) poderia mostrar metade se o jogo mudou a configuração. Muito baixa.

### O que o revisor pode pedir sem codar
1. **Do usuário (barato):** o `.info` do log do build testado; os builds `9657d6d` (bom, já visto) e `26fa6b2` lado a lado com a
   mesma cena; o arquivo de cache de shaders do jogo (`user\cache\shader\0400486024dec000\vulkan.bin`), que serializa o código dos
   shaders e permite listar os opcodes depois do ponto de recusa antigo; dois `logs -Pack` com `EDEN_BACK_THREAD_STATS=1`.
2. **Por leitura:** para H2, o fluxo de `PrepareRegisterPressure` com `reserved` alto; para H1, as formas `0x4` de todos os
   opcodes uniformes que o bloco de reescrita já aceita (a confusão forma `0x4`/`0x8` pode estar em mais de um deles, porque
   a mesma pista vale para `0x2a5`, `0x825`, `0x2a4`/`0x8a4`).
3. **Diagnóstico (decisão do revisor, não pedido):** pular um shader por endereço e um histograma de opcodes por shader. Se aceitos,
   viram pedido ao codador com chave temporária e destino.

## O0.9 Nona rodada: fim do vídeo e cena do jogo (usuário roda, planejador analisa; 2026-11-08)

Build `50e7b95` (já com a correção do `0x4a4`, `26fa6b2`; complementa O0.7 e O0.8). Só investigação, nada pedido ainda.

- **Fim do vídeo de abertura:** sem a chave, o jogo fica numa tela preta "viva" ao iniciar: 60 FPS, 120 draws/s,
  0 dispatches/s, e o jogo devolve a imagem 7 do decodificador ~2,9 milhões de vezes com a mesma fence `10260`
  (`native_video_decoder.cpp:739`). É o caso que `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1` cobre (`:695-715`, vídeo de título do
  Mario Kart World no Eglantine). **Com a chave, o jogo prosseguiu** para o jogo (verificado pelo usuário). A chave é
  opt-in; virar padrão é mudança de comportamento (AGENTS 4) e pede validação também no Bananza, que tem o mesmo laço
  depois do vídeo (O0.2 do Bananza, `handoff-planner.md` 6).
- **No jogo, com a chave:** tela preta com só a legenda. Hipótese: um passe de pós-processamento ou de composição da
  cena 3D que roda errado (a interface, desenhada depois, aparece).
- **Metade de cima do vídeo, com a correção do `0x4a4`:** começa normal, vira um artefato roxo e escurece aos poucos até
  preto (captura do usuário). Padrão de realimentação temporal (um passe que lê o próprio resultado anterior e acumula
  lixo); reforça H1/H2 de O0.8 (um shader que roda agora, traduzido errado) e enfraquece H4 (coerência daria imagem
  velha, não lixo que decai).
- **Para separar:** a mesma sequência (vídeo até o fim, iniciar, com a chave ligada) no braço `Pai` em `9657d6d` (antes
  do S5). Imagem no jogo lá e preta aqui põe as duas telas pretas na conta do S5 (H1 ou H2 de O0.8).

## O0.10 Bisseção visual da tela de título (usuário, 2026-11-08) e braço de teste

Capturas do usuário na tela de título (registro visual): `9657d6d` (só S3) mostra a tela inteira (céu, lua, cavalo); `17f8e3f`
(S5: `0x4a4` com o erro e a reserva nova) perde o fundo na metade de cima. Com `26fa6b2` (`0x4a4` corrigido, reserva nova
mantida) o usuário já tinha relatado a metade de cima preta (O0.8). Logo a diferença que sobra entre bom e ruim é a
**reserva (`17f8e3f`)** ou o código depois do `0x4a4` que passou a rodar (H1/H2 de O0.8). O revisor, em
`history/review-queue-2026-11-08.md` 3 (S5 B2), achou um caminho real da reserva sem teste: com a fonte `a` estendida, a
fonte `c` não é marcada (`lower_to_maxwell.h:86-87`, `||` em curto-circuito), e a segunda passada vira obrigatória.

**Braço de teste:** branch `tempo` em `ccbfeed` = `dev` (com `26fa6b2`) **sem** `17f8e3f` (revertido; harness nativo puro
3/61 passa). Só para o A/B, não entra no `dev`. Leitura: tela de título inteira em `ccbfeed` põe a culpa na reserva (H2);
metade preta também lá põe no código novo depois do `0x4a4` (H1).

## O0.11 Resultado do braço `ccbfeed` (usuário, 2026-11-08)

Tela de título em `ccbfeed` (dev com `26fa6b2`, **sem** a reserva `17f8e3f`): a metade de cima continua sem o fundo
(captura do usuário). **A reserva não é a causa** da metade preta (H2 de O0.8 retirada como causa; o B2 do revisor
continua valendo como falta de cobertura). Fica **H1**: os três shaders que eram rejeitados no `0x4a4` em `9657d6d`
(`…bd700`@0x4330, `…c2f00`@0x2830, `…dda00`@0x3ec0) agora são traduzidos e rodam, e algo neles sai errado: o próprio
`0x4a4` corrigido ou instruções depois dele, que nunca tinham rodado num jogo.

**Evidência disponível:** com `dump_guest_shaders` ligado (está ligado na configuração do usuário), cada programa nativo
rejeitado foi gravado inteiro em `user/dump/<titleid>_native_<base>_rejected_at_<offset>.bin`
(`shader_environment.cpp:600-620`). As rodadas de `7c6b6b5` e `9657d6d` gravaram os três shaders. Com esses arquivos, o
codador roda o `LowerToMaxwell` na nuvem sobre o código real, lista as instruções traduzidas depois do ponto antigo de
rejeição e as executa no IR, procurando a primeira divergência (AGENTS 8).

## O0.13 Bisseção exata da tela de título (usuário, 2026-11-08) e o que destrava o S7

Capturas do usuário, mesma cena, mesma configuração (Vulkan, Fast, docked, 1x): **`85d624a` mostra a tela inteira**;
**`1ea4676` tem a metade de cima preta**. São commits consecutivos (`git log 85d624a..1ea4676` = só `1ea4676`), e o único
efeito de produção de `1ea4676` é **aceitar o `0x4a4`** (UIMAD uniforme com imediato `0x3c00`) em `lower_to_maxwell.h`
(verificado no diff). Somado a O0.11 (`ccbfeed`, sem a reserva, também preto) e a `26fa6b2` (`0x4a4` → `0x424`, também
preto): **a metade preta aparece quando os três programas `…bd700`, `…c2f00`, `…dda00` passam a rodar**, com qualquer das
duas traduções do `0x4a4` (verificado por bisseção visual; uma rodada por braço).

**Leitura (hipótese):** com os três recusados (dispatch pulado) a imagem fica certa; logo a saída deles não é necessária
para a imagem visível e, rodando, eles **escrevem algo errado por cima** (endereço ou valor). O imediato `0x3c00` = 15.360
tem cara de passo de linha (3840 × 4 B ou 1920 × 8 B); um passo/endereço de linha errado num passe que escreve em parte da
imagem explicaria a faixa preta. Também possível: o `0x4a4` está certo e o erro está numa instrução depois dele, que nunca
tinha rodado (H1 de O0.8/O0.11). Nada disso foi testado.

**O que destrava o S7 (opção 1 de S7, agora disponível):** o `85d624a` recusa os três programas **no `0x4a4`** e o dump
(`shader_environment.cpp:600-620`) grava o programa nativo inteiro. Com `dump_guest_shaders` ligado, a rodada do usuário
nesse braço deve ter deixado em `user\dump` os arquivos `<titleid>_native_296c4bd700_rejected_at_4330.bin`,
`..._296c4c2f00_rejected_at_2830.bin` e `..._296c4dda00_rejected_at_3ec0.bin` (bases e offsets de O0.8; confirmar pelos nomes).
Com eles, o codador faz o S7 como pedido: tradução atual, instruções depois do ponto antigo, execução no IR com valores
conhecidos, e comparação do `0x4a4` em `0x424`/`0x824` e com o Eglantine `78743f3` pelo `tools/native-lowering-diff`.

### O0.13.1 Leitura dos três programas (planejador, 2026-11-08; só leitura e o nosso `LowerToMaxwell`)

Arquivos do usuário (braço `85d624a`): `0400486024dec000_native_296cabd700_rejected_at_4330.bin` (1.385 instruções),
`..._296cac2f00_rejected_at_2830.bin` (717), `..._296cadda00_rejected_at_3ec0.bin` (1.172). As bases mudaram de `0x296c4…`
para `0x296ca…` entre sessões; os offsets são os mesmos.

- **Verificado:** o `dev` atual aceita os três inteiros (`tools/native-lowering-diff/drv.cpp` só com o nosso header).
- **A `0x4a4` é a mesma nos três:** `UIMAD UR14 = UR4 * UR14 + 0x3c00` em `bd700` (`040e74a4 00003c00 0f8e020e`); em
  `c2f00`/`dda00`, ~~`UR4 = UR4 * UR4 + 0x3c00`~~ (**retirado**: é `UR4 * UR8` e `UR4 * UR6`, S7.1) (`040474a4 00003c00 0f8e0208/0f8e0206`). Pela ISA (forma `0x4` = imediato no
  somando, como em `0x423`/`0x623`) e pelo Eglantine `78743f3`, que mapeia para `0x424` com o **mesmo** caminho
  `multiply_low` e a **mesma** reescrita uniforme (comparado linha a linha: `lower_to_maxwell.h:335-349` e `:1017-1032` daqui
  contra `:325-361` e `:883-898` de lá), a tradução atual coincide com a referência. **O `0x4a4` provavelmente não é a causa**
  (por leitura; não executado no IR).
- **Depois do ponto antigo**, as instruções que só aparecem a partir dali: `0x944` nos três; `0x291` em `bd700` e `c2f00`;
  `0x23c`, `0x81c`, `0x831`, `0x94d`, `0x986` só em `bd700`. O `0x944` é sempre `@P0 CALL.REL.NOINC +0x10` seguido de um
  `BRA` para trás e de `EXIT` (ex.: `bd700` `0x5660`). É o fim de um laço que termina com `STG`s (`0x986` em `0x5630-0x5650`).
  Os dois tradutores o baixam como `@P0 BRA` para o `EXIT`; o nosso exige também que o `BRA` feche um laço
  (`[merge-call-noinc-skip]`, `lower_to_maxwell.h:3438-3456`). Forma coerente, mas é o primeiro laço com escrita global
  desses programas que roda: candidato a examinar junto com o cálculo de endereço das `STG`.
- **Não feito (fica para o S7 do codador):** execução no IR. A sessão do planejador não compila código de fork.

### O0.13.2 Só no vídeo: o lado da entrada (usuário e planejador, 2026-11-08)

**Observação do usuário:** a metade preta aparece só nas cenas de vídeo (a tela de título é um vídeo). Junto com O0.8 (os
mesmos programas `0x296c…` na abertura), os três programas são do **caminho de vídeo do jogo**.

**Verificado:** com pool NV12 o serviço grava os planos como decodificados, em layout **pitch-linear**, e "a conversão de cor
fica com o jogo" (`native_video_decoder.cpp:541-558`); o descritor NV12 devolvido ao jogo (`:1394-1403`) dá offset, pitch e
offset de croma nesse layout. Os pools BGRA (código 5) são gravados **block-linear** e o descritor diz pitch-linear (comentário em
`:1378-1386`). Nenhuma linha de log diz qual tipo de pool o Ocarina cria (só a de descritor BGRA, uma vez).
Também verificado: a gravação NV12 chama `InvalidateRegion` **antes** do `WriteBlock` (`:556-557`).

**Hipóteses do lado da entrada (nenhuma testada), para o S7 conferir junto com a tradução:**
- **E1 layout:** os shaders leem o pool (LDG/TLD) com um layout diferente do que gravamos (pitch, alinhamento da linha, offset do
  croma, block-linear). `0x3c00` = 15.360 = 30 GOBs × 512 B, uma linha de GOBs de uma superfície de 1920 B de largura, ou 8 linhas
  de 1920 B; os dois casos combinam com endereço de imagem.
- **E2 coerência:** o GPU usa dado velho do pool porque a invalidação vem antes da gravação da CPU (`:556-557`), ou porque a escrita
  do serviço não chega ao cache de buffer que o dispatch lê. Contrato de coerência (`gpu-contract-inventory.md`), não do tradutor.
- **E3 tradução** (O0.13.1): o laço com `STG` e a saída por `CALL.REL.NOINC`.
O ponto de partida do S7 passa a ser **o que esses programas leem e escrevem** (endereços de LDG/TLD/STG em função dos uniformes e
do descritor), não só as instruções depois do ponto antigo.

### O0.13.3 Rodada em `f5cb965` (usuário, 2026-11-08; capturas)

- **Menu "Load" com o vídeo ao fundo:** a faixa preta cobre a **metade de cima, ~51% da altura** do vídeo (medido na captura:
  borda em ~331 de 653 px da área do vídeo; ±1%). A borda é reta e fica no mesmo lugar: aponta para cálculo de endereço ou de
  divisão do trabalho (E1/E3 de O0.13.2) mais que para coerência (E2), que tende a variar de quadro para quadro (hipótese).
  A miniatura do save também é preta (é captura da cena do jogo, preta abaixo).
- **No jogo (Kokiri Forest):** cena 3D toda preta, só a interface (corações, "Move"/"Change View"), 30 FPS, com S9 famílias 1-3.
  Coerente com S8 (o tradutor recusava 135 programas gráficos; o S9 cobre só parte do PR #87, e IPA/comparação estendida/`0x81a`
  não estão nele). Falta o log desta rodada para contar as recusas restantes por motivo.

### O0.13.4 Log da rodada `f5cb965` (planejador, 2026-11-08; `20261108-202017_Main_base_f5cb965`)

**Vídeo: o pool é NV12 (verificado).** As linhas `Native video 1920x1080: ... convert+swizzle 0.0, write 0.0` (média de 60
quadros, ~40 linhas entre 42 s e 61 s) só podem vir do caminho NV12: os cronômetros de conversão e gravação existem só no ramo
BGRA (`native_video_decoder.cpp:559-564`). A linha de descritor BGRA (`:1385`) não aparece. Logo a observação de S7.1
(`0x3c00` = 2 × 7.680, pitch BGRA) **não se aplica**; no NV12 de 1920 o pitch é 2048 e `0x3c00` = 7,5 linhas. O S7 deve ler os
três programas contra o layout NV12 (`native_video_layout.h:89-100`, `chroma_offset = 2048 × 1080`). Decodificação: gav1,
13–22 ms/quadro (O1g continua pertinente).

**Jogo: recusas restantes (medido, uma rodada).** 71 programas nativos distintos recusados (272 mensagens). Por programa:

| Motivo | Programas |
| --- | --- |
| `native IPA interpolation mode` | 28 |
| `unsupported native opcode` (`0x81a` 43 mensagens, `0xb07` 18) | 20 |
| `native uniform-handle texture sample mode` | 9 |
| `native swizzled add mode` | 3 |
| `native register shadowing mode` (as 43 mensagens são todas `0x810`, o S6) | 3 |
| `native uniform shift mode`, `native geometry ISBERD mode` | 2 cada |
| texture gather, texel fetch, global store width, global reduction | 1 cada |

Efeito no trabalho (relatório `Work outcomes`, fim da rodada): **draws gravados ~18,5 mil/s, recusados sem pipeline ~9,4 mil/s**
(um terço dos draws cai) e **dispatches recusados por exceção ~860/s** (contra ~3 mil/s gravados; 57.344 pulados até 144 s). A cena
preta é coerente com isso. **Ordem para a cena do jogo:** S6 (`0x810`, já pedido), IPA, `0x81a`, `0xb07`, amostragem com handle
uniforme; cada família medida contra esta lista (contagem por motivo no log da rodada seguinte).

### O0.13.5 Resultado do S7.1 e decisão (planejador, 2026-11-08)

S7.1 (`native-shader-gaps.md`, `615b5cc`, ferramenta `tools/native-s7-probe`): **nenhuma divergência achada** no trecho pedido.
`bd700` é o único que lê o vídeo (19 `TLD` numa textura, índice 0x16) e grava 60 × 15 tiles de 32 × 72 px (1920 × 1080); `c2f00` e
`dda00` só usam `LDG`/`STG` e parecem uma rede pequena (HMMA, bias, ReLU; hipótese do codador). O fim do `c2f00` bate 128/128 com
uma referência independente; `bd700`/`dda00` sem oráculo no fim. E3 sem evidência contra; E1 não decidível pelos programas; E2 aberta.

**Leitura do planejador (hipótese):** com os três pulados a imagem fica certa, e a rede tem cara de pós-processamento do vídeo
(realce ou escala sobre o quadro base). Se o resultado for somado ou composto sobre o quadro, um dado errado na entrada (pesos ou
ativações por `LDG`, quadro por `TLD`) ou na saída apaga a região. A borda (~51%, y ≈ 540–560) cai **dentro** da linha 7 de tiles
do `bd700` (y 504–576), não numa fronteira: argumento contra dispatch parcial do `bd700`, não contra os outros dois, cujo recorte
não conhecemos.

**Decisão:** antes de qualquer contrato (E2), um diagnóstico que diga **qual dos três escreve a faixa**: pedido O1h.

### O0.13.6 Captura com RenderDoc antes do O1h (planejador, 2026-11-09; pergunta do usuário)

Caminho mais genérico e sem código: **captura de quadro com RenderDoc** no Windows (AGENTS 8, passo 3: conteúdo antes e depois de
cada dispatch). Verificado no código: o emulador já integra o RenderDoc (`core/tools/renderdoc.cpp`, `core.cpp:327-328`, opção
"Enable Renderdoc Hotkey" em Debug, `configure_debug.ui:385`) e, com a ferramenta presa, nomeia cada módulo SPIR-V como
`Shader <hash>` (`vk_pipeline_cache.cpp:1348-1350`). A captura mostra cada `vkCmdDispatch`/draw em ordem, com entradas e saídas;
o primeiro evento em que a metade de cima fica preta é o culpado, seja de um dos três programas, seja de outro passe. Interferência
declarada (AGENTS 5.9): a captura serializa o quadro e espera a GPU; um defeito de coerência que dependa de corrida pode sumir na
captura, e isso por si já é evidência para E2.

**O1h fica em espera** até a captura: se ela apontar o evento, o O1h não é necessário; se a saída estiver só em buffers e for difícil
de ler, ou o defeito sumir na captura, o O1h volta (bisseção automática, que serve para qualquer jogo).

### O0.13.7 Ferramentas externas: estado e O1h liberado (planejador, 2026-11-09)

RenderDoc: captura feita, replay recusado (`VK_ERROR_INVALID_OPAQUE_CAPTURE_ADDRESS`: o endereço de GPU dos buffers não pôde ser
reservado de novo). Nsight Graphics: captura em arquivo abre com realocação sem endereço fixo (buffers lidos por ponteiro podem vir
errados no replay); Frame Debugger ao vivo fica muito lento na abertura (rastreio de escrita coerente e cache de pipelines em disco).
O uso de *descriptor buffer* e *buffer device address* pelo emulador (`vulkan_device.cpp:725-749`, `vk_buffer_cache.cpp:77-122`) é o
que as ferramentas têm dificuldade de reproduzir. **O O1h sai da espera** e segue em paralelo: não depende de ferramenta externa e
serve para qualquer jogo. Se as ferramentas continuarem falhando, item seguinte candidato: opção de depuração que desliga descriptor
buffer/BDA com ferramenta presa (interferência declarada).

### O0.13.8 Captura no Nsight Frame Debugger (usuário, 2026-11-09; quadro #819 na tela de título)

- Quadro com 295 eventos e **7 draws**; o vídeo entra pelo `vkCmdDrawIndexed` 184 (6 índices, um retângulo); depois dele o alvo
  já tem o vídeo com a faixa. Os draws 239–276 são a apresentação do emulador (viewport 1280 × 720).
- ~~**A textura que o 184 amostra já tem a faixa**~~ **retirado** (export do API Inspector do evento 184, 2026-11-09: o FS amostra
  **outra** imagem, `0x…a0886a06d0`, view `B10G11R11_UFLOAT`, binding 1, sampler linear/clamp; a imagem abaixo não é a entrada do 184,
  e o papel dela no quadro é desconhecido). Registro original: imagem `0x…a0886a00d0`, **2560 × 1440**,
  `A8B8G8R8_SRGB`, 15,7 MB (= 2560 × 4 × 1536: block-linear com blocos de 128 linhas), **revisão 0, evento 0**: nenhum comando
  Vulkan deste quadro a escreveu; o conteúdo vem de antes (upload do cache de texturas ou quadro anterior). Linhas de cima pretas
  (~51%), de baixo com o vídeo. Logo **o draw não é o culpado; quem preenche essa imagem é**.
- **Hipótese principal (planejador):** o vídeo 1920 × 1080 vira 2560 × 1440 pela "rede" (`c2f00`/`dda00`, escala), que grava por `STG`
  na memória do convidado que é a própria textura; o cache de texturas depois copia dessa memória para a imagem Vulkan. Se só parte
  da faixa for vista como escrita pela GPU (faixa marcada pelo binding de storage) e o resto vier da RAM do convidado (vazia, preta),
  sai exatamente uma faixa reta. Pista numérica: o binding de ponteiro nativo é limitado a **8 MiB** (`storage_buffer_size.h:10-19`)
  e a imagem tem 15,7 MB; a parte preta tem ~8 MB. Não fecha exato e a ordem (de cima preto) ainda não se explica; é hipótese até ver
  o evento que escreve a imagem. Contrato: `gpu-contract-inventory.md` (buffer escrito pela GPU lido como textura), E2 de O0.13.2.
- **Próximo passo (usuário):** "Next Frame" no Frame Debugger até um quadro em que a imagem tenha revisão > 0, e ver o evento que a
  escreve (cópia de buffer para imagem, com as regiões, ou dispatch).

## O1. Rascunho do desenho do K1 (planejador, 2026-11-08, árvore `8e0d246`; contrato, rodada única)

**Fatos (verificado):**
- O tipo 3 não existe: `ArbitrationType` só tem 0–2 (`core/hle/kernel/svc_types.h:74-78`); o validador o rejeita com
  `ResultInvalidEnumValue` (`svc/svc_address_arbiter.cpp:30-39`).
- O valor é truncado no wrapper de 64 bits: `SvcWrap_WaitForAddress64` converte X2 para `int32_t` (`svc.cpp:1640-1645`);
  `WaitForAddress` (`svc_address_arbiter.cpp:44`), `KProcess::WaitAddressArbiter` (`k_process.h:494`) e
  `KAddressArbiter::WaitForAddress/WaitIfEqual` (`k_address_arbiter.h:44-62`) são `s32`.
- A leitura e a comparação são de 32 bits (`k_address_arbiter.cpp:306-331`) e o alinhamento exigido é de 4 bytes
  (`svc_address_arbiter.cpp:51`).
- `Memory::IsValidVirtualAddressRange` calcula `base + size` sem verificar volta (`core/memory.cpp:919-929`).

**Mecanismo proposto:**
1. `ArbitrationType::WaitIfEqual64 = 3`; aceito pelo validador **só** no ABI de 64 bits. No ABI de 32 bits o valor
   continua `s32` e o tipo 3 é rejeitado com `ResultInvalidEnumValue` (hipótese de ABI a confirmar pelo codador numa
   fonte verificável de SVC do Horizon, por exemplo os cabeçalhos do Atmosphère/libnx; se o 32 bits aceitar, o
   desenho volta como delta).
2. O valor passa a `s64` na cadeia do ABI de 64 bits: wrapper (X2 inteiro), `WaitForAddress`,
   `KProcess::WaitAddressArbiter`, `KAddressArbiter::WaitForAddress`. Tipos 0–2 continuam comparando os 32 bits baixos
   como hoje (sem mudar a semântica deles).
3. `WaitIfEqual64`: alinhamento de 8 bytes (`ResultInvalidAddress` se não), leitura de 64 bits do usuário validada
   (`ResultInvalidCurrentMemory` em falha), comparação de 64 bits e enfileiramento sob a mesma trava do scheduler que
   o `WaitIfEqual` usa; timeout, cancelamento por término e sinalização idênticos ao tipo 2. `SignalToAddress` não muda.
4. `IsValidVirtualAddressRange` recusa faixa que dá a volta (`size != 0 && base + size < base`) antes do laço.

**Testes (o codador escolhe onde, preferindo um arquivo puro na nuvem; o que só roda no `tests.exe` é declarado):**
mesmos 32 bits baixos com altos diferentes (não acorda/compara errado); bits altos não nulos iguais (espera);
desalinhado a 4 mas não a 8; faixa inválida e que cruza página; timeout zero, positivo e infinito; acordar por sinal e
por término; regressão dos tipos 0, 1 e 2; tipo 3 no ABI de 32 bits rejeitado; faixa com volta recusada. Mutações:
comparar só 32 bits; alinhamento de 4 no tipo 3; truncar no wrapper; sem verificação de volta.

**Validação no Windows:** build, `tests.exe`, e o Ocarina: o boot avança além do ponto do O0 (log), sem regressão de
FE/Bananza no boot (uma abertura de cada, sem A/B: não toca caminho quente).

**O que derrubaria:** o O0 mostrar que o Ocarina não chega ao tipo 3 (o bloqueio é outro); uma fonte de ABI que
contradiga o item 1.

## O1.1 Revisão do rascunho K1 (revisor, 2026-11-08, árvore `eb36db3`)

**Veredito: direção aceita, sem [B] no rascunho; fechar as ressalvas abaixo antes de implementar.**
A cadeia inteira precisa preservar X2 e a comparação de 64 bits; enum isolado não basta. O1 cobre alinhamento,
erro de leitura, teste/enfileiramento sob a trava do scheduler, timeout, término, sinalização e regressão dos tipos
antigos. Não há port nem implementação liberada por este parecer; o planejador ainda escreve o desenho fechado.
Referências abaixo relativas à raiz do repositório. Verificado significa leitura nesta árvore, sem execução.

**Bloqueantes desta parte:** nenhum. A confirmação do ABI já é uma condição explícita de O1; ela não pode ser
tratada como uma decisão local de implementação. Contradição volta como delta conforme o próprio rascunho.

- **[D] ABI e fonte geradora.** O tipo 3 no ABI de 32 bits continua hipótese, não fato provado pelo wrapper local.
  Obter a fonte verificável prevista em O1 antes de fechar/liberar a execução; investigação do codador pode fornecer
  essa evidência. Conferir também a largura e disposição dos argumentos nessa fonte, sem deduzi-las do nome
  `WaitForAddress64`. Hoje `WaitForAddress64From32` e `WaitForAddress64` convergem na mesma função s32
  (`src/core/hle/kernel/svc/svc_address_arbiter.cpp:89-101`). `svc.cpp` e `svc.h` são gerados; a definição s32 está
  em `tools/svc_generator.py:63`. O fechamento deve abranger a fonte de geração e o resultado, mantendo o ABI de
  32 bits e a interpretação **s32 dos bits baixos** nos tipos 0/1/2; ampliar a comparação signed deles para s64
  mudaria, por exemplo, o teste de valores negativos em WaitIfLessThan.
- **[D] Leitura validada e testes ligados à produção.** O helper atual `ReadFromUser` sempre devolve true depois de
  `Read32` (`src/core/hle/kernel/k_address_arbiter.cpp:29-32`); não é evidência de erro validado para a nova leitura.
  Exigir o caminho de validação/leitura de O1 e um teste que alcance o wrapper efetivo para a mutação de truncamento,
  além da contabilidade pura. Uma leitura de oito bytes alinhada a oito não cruza uma página de 4 KiB: separar esse
  caso dos testes de faixas multipágina do helper, sem fabricar uma leitura aceita que viole o próprio alinhamento.
  Preservar o comportamento vigente de faixa vazia ao acrescentar a recusa de overflow
  (`src/core/memory.cpp:919-929`); não ampliar o escopo para consertar os árbitros antigos nesta entrega.
- **[D] Grau da evidência O0.1.** O log avulso foi analisado pelo planejador, não está disponível nesta árvore e não
  foi reanalisado aqui. `ResultInvalidEnumValue` é compatível com o validador de WaitForAddress
  (`src/core/hle/kernel/svc/svc_address_arbiter.cpp:30-39,52`), mas não identifica a SVC. Manter K1 como hipótese
  forte da causa do boot, e a feature ausente como fato independente. Trace pode separar a causa; não é um novo
  portão para desenhar o contrato geral. Boot avançar depois da correção apoia a hipótese; persistência do mesmo
  erro pede identificar a SVC, não concluir automaticamente que a comparação de 64 bits falhou.

**Verificação:** só leitura de O1/O0.1, A1/critérios da auditoria, K1 do estudo, arquitetura 2.3 e cadeia local de
SVC/árbitro/memória/gerador. Nenhum build, harness, sonda, mutante, sanitizer, consulta externa, MSVC, jogo ou A/B;
pedido de revisão só por leitura. Gates Windows de O1 mantidos, sem promessa de renderização correta do Ocarina.

## O1h. Pedido: pular programas nativos por hash, como diagnóstico (planejador, 2026-11-08; classe localizada)

**Por que localizada:** desligado por padrão, usa o caminho de recusa que já existe ("native shader dispatch skipped",
`kepler_compute.cpp:194-200`), não muda tradução nem padrão; serve para localizar a primeira divergência (AGENTS 8, passo 4:
desligar um passe). Não é conserto nem escolha de comportamento, por isso fica fora da L4, como as outras chaves de diagnóstico
(`EDEN_LIST_DIAG`). Identifica o programa pelo **conteúdo**, nunca pelo jogo (AGENTS 4).

1. **Chave** `EDEN_NATIVE_SKIP_HASH=<hex>[,<hex>...]`: `CityHash64` dos bytes do programa nativo (os mesmos que o dump grava,
   `shader_environment.cpp:617`), **sem** o `NATIVE_TRANSLATOR_SALT` (`:200-202`), para não mudar com a versão do tradutor. Lida uma
   vez; valor inválido vira erro no log e a chave fica desligada (AGENTS 5.1).
2. **Efeito:** programa com hash na lista é tratado como recusado (mesmo caminho e mesma contagem de dispatches pulados), com uma
   linha de log **por programa**, uma vez: hash, base, "skipped by EDEN_NATIVE_SKIP_HASH". No caminho quente, nada além do que a
   recusa já faz; a comparação acontece na tradução, uma vez por programa.
3. **Hashes dos três** calculados dos `.bin` e escritos no relato, prontos para o usuário colar.
4. **Registro** em `docs/env-switches.md` no mesmo commit, com destino: **apagar quando o S7 fechar**.
5. **Teste** do que for puro (parse da lista: um, vários, inválido); mutação no parse derruba o teste (AGENTS 5.3).
6. **Não fazer:** tradutor, serviço de vídeo, coerência; nada ligado por padrão.

**Windows (usuário):** tela de título do Ocarina, cinco rodadas, uma captura cada: sem a chave; só `bd700`; só `c2f00`; só `dda00`;
os três (controle: deve igualar o `85d624a`). Conferir no log a linha de skip. Leitura: a rodada isolada que devolve a imagem inteira
aponta o programa que escreve a faixa; se só os três juntos devolvem, é a cadeia (a entrada de um vem da saída de outro).

### O1h.1 Relato da entrega (codador, 2026-11-09; base `6e28cc6`; `94c92ed` parser e teste, `96185b7` chave e registro)

- **Feito (itens 1 a 5):** `EDEN_NATIVE_SKIP_HASH=<hex>[,<hex>...]`, lida uma vez em `LowerNativeCode` (`shader_environment.cpp`,
  logo depois de `NativeProgramKey`, vale em qualquer `EDEN_NATIVE_FRONTEND`). O hash é `CityHash64` de `native` inteiro, os mesmos
  bytes do dump de recusados, sem o sal. Programa listado lança `Shader::RuntimeError` antes de qualquer tradução, o que cai no
  caminho de recusa existente (`kepler_compute.cpp:193-200`, dispatch pulado e contado); linha de log por programa, uma vez
  (`hash=… base=… skipped by EDEN_NATIVE_SKIP_HASH`), mais um aviso na leitura da chave. Token inválido: erro no log e a chave
  inteira fica desligada (tudo ou nada, para um erro de digitação não pular só parte). Parser puro em
  `shader_recompiler/frontend/ampere/skip_hash.h`. Registro em `env-switches.md`, destino: apagar quando o S7 fechar.
- **Hashes (item 3), calculados com o `common/cityhash.cpp` do repositório sobre os três `.bin` do usuário:**

  | Programa | Bytes | `EDEN_NATIVE_SKIP_HASH` |
  | --- | --- | --- |
  | `…bd700` (`rejected_at_4330`) | 22160 | `a7a1c39d6c026f56` |
  | `…c2f00` (`rejected_at_2830`) | 11472 | `64cc781f7815f2bf` |
  | `…dda00` (`rejected_at_3ec0`) | 18752 | `d8d579bebf2877ba` |

  Os três juntos: `a7a1c39d6c026f56,64cc781f7815f2bf,d8d579bebf2877ba`. **Suposição a conferir no log:** o dump grava o `native`
  capturado, e o hash do build novo é do mesmo vetor; se a captura tiver outro tamanho, a linha de skip não aparece e o hash
  impresso no log de recusa do programa (`Native shader … skipped`) deve ser usado no lugar.
- **Verificado na nuvem:** `ir_suite.sh 'Native skip-hash*'`: 1 caso, 25 asserções. Mutações (cada uma derruba o caso por asserção):
  `hash << 4` → `<< 3` (1 falha), sem limpar a lista no erro (1), limite de 16 → 17 dígitos (1); sem mutação, passa.
  `shader_environment.cpp`: só `g++ -fsyntax-only` (sem erro); não foi compilado nem ligado.
- **Não compilou/rodou na nuvem:** `shader_environment.cpp` (build do usuário é a primeira compilação real), o caminho de recusa
  com a chave, e o jogo. Nenhuma instrumentação no caminho quente: a comparação ocorre uma vez por programa na tradução, e com a
  chave desligada resta só o `static const` já inicializado e um `empty()`.
- **Para o Windows:** o roteiro de O1h (cinco rodadas na tela de título). Conferir em cada log a linha de aviso da chave e as
  linhas `skipped by EDEN_NATIVE_SKIP_HASH` esperadas (1, 1, 1 ou 3).

### O1h.2 Removido (planejador, 2026-11-09)

A chave saiu do código em `964c661` (mecânica), pelo destino registrado: o S7 fechou quanto à causa (O0.13.10). Registro em
`env-switches.md`, seção "Removidas".

