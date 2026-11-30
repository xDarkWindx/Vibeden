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


<!-- moved from docs/ocarina-plan.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### O0.19.1 Parecer do desenho sobre `97d644a` (revisor, 2026-11-10)

**Veredito:** bloqueado. [B] abertos: O5-B1. O mecanismo está certo e cabe na arquitetura (regra geral no emissor, três
arquivos, nada por jogo, aproximação contada); o que bloqueia é uma metade do conserto sem teste obrigatório.

- **Conferido, sem achado (verificado por leitura, salvo onde diz medido):**
  - O0.18.4: os dois `git diff` de `src/shader_recompiler` são vazios e `4eb1959` é ancestral de `3151150`, `b7453ec`,
    `fc6d5b8`, `a99d42c`, `aa6cfdb` e `45dca14`.
  - Defeito: no `dev` o módulo `centroid-smooth` do harness traz `InterpolateAtCentroid` sobre uma cadeia de acesso de
    `gl_FragCoord` (medido, desmontagem). A frase do `FragCoord` confere (`interfaces.adoc`); com uma amostra a posição de
    interpolação é o centro (`shaders.adoc`), então só difere com multisample; o `spirv-val` só confere capacidade, tipo,
    ponteiro e classe `Input` (`validate_extensions.cpp`).
  - Testes (medido na sonda): o caso com as quatro asserções do rascunho falha no `dev` e passa com a correção; as três
    mutações do rascunho caem por asserção; trocar também o genérico por `OpLoad` (braço G) cai.
  - Outros caminhos: a lambda `load` de `EmitGetAttribute` é o único ponto do backend SPIR-V que emite `InterpolateAt*`;
    `indexed_load_func` (`spirv_emit_context.cpp`, `DefineAttributeMemAccess`) só usa `OpLoad` e o frontend recusa IPA
    indexada centroid; não há `InterpolateAtSample` nem `InterpolateAtOffset`; nenhum shader de host usa centroid.
  - `RescalingPass`: `PatchFragCoord` preserva a flag, e a leitura reescrita passa a ser contada. A recusa de `VisitMark`
    tem de ficar: o marcador `0xDEADBEEF` substitui a flag, e a leitura sairia no centro **sem contar**. `FoldFPMul32`: com
    o conserto os dois W são o mesmo valor no SPIR-V, então o fold coincide com o que seria emitido; S10-D1 segue aberto
    para outro produtor.
  - Cache: `PipelineCache::CreateGraphicsPipeline` chama `EmitSPIRV` em toda criação, inclusive as de `LoadDiskResources`;
    `vulkan.bin` guarda a chave e o programa do jogo, não SPIR-V; `NATIVE_TRANSLATOR_SALT` versiona o lowering, que não
    muda. `vulkan_pipelines.bin` é do driver e chaveado pelo conteúdo: os módulos mudados erram uma vez e são recompilados.
    Não precisa subir `CACHE_VERSION`.
- **[B] O5-B1:** o plano de testes deixa sem teste obrigatório a metade `PointCoord` do conserto. O mecanismo põe
  `PointSpriteS/T` na regra, mas o caso é condicional ("se o contexto do harness definir `point_coord`...; senão a lacuna
  vai no relato"), e nenhum outro caso proposto lê `PointCoord`. Evidência (medido na sonda, uma rodada): com a correção
  aplicada só à posição, como fez o braço P (`aa6cfdb`), e `PointSpriteS/T` ainda em `OpInterpolateAtCentroid`, as quatro
  asserções obrigatórias do rascunho passam (1 caso / 530 asserções): é teste que passa com e sem essa metade (`AGENTS.md`
  5.3). A condição do rascunho não se aplica: o contexto do harness define `point_coord` sem alcançar código não ligado
  (caso de sonda com `loads` de `PointSpriteS/T`, 1 caso / 248 asserções, módulos aceitos pelo `spirv-val`). Entrar na
  regra está certo, não é excesso de escopo (O5-D6). Fecha quando: o fechamento torna obrigatório o caso `PointSpriteS/T`
  centroid (nenhum `InterpolateAt*`, capacidade ausente, duas cargas de variável `BuiltIn PointCoord`, contador 2 com
  centroid e 0 sem), acrescenta a mutação "devolver a função de interpolação ao `PointCoord`" derrubando-o por asserção e
  tira a cláusula "senão a lacuna vai no relato"; ou tira o `PointCoord` do escopo dizendo o que a leitura centroid dele
  passa a fazer (recusa explícita, com teste), porque deixá-lo em `InterpolateAt*` mantém a mesma classe de defeito.
- **[D] O5-D1 (a concessão é aceitável e mais estreita do que o rascunho diz):** no cancelamento de perspectiva o erro
  some. O programa nativo recebe `a × W` (`TranslatorVisitor::IPA`, "Cancelling perspective") e multiplica pelo recíproco
  do **seu** `PositionW`; com o conserto os dois W são o mesmo `OpLoad` de `FragCoord.w`, e o resultado é o varying no
  centroid, exato a menos de arredondamento (a álgebra é verificada por leitura; que os programas do Ocarina seguem o
  padrão `(a × W) × rcp(W)`, o mesmo que `FoldFPMul32` reconhece, é hipótese: não li os programas nem executei em GPU).
  Aproximado fica só o uso direto de posição ou `PointCoord` centroid pelo programa, e o programa que mistura
  localizações. Nenhuma regra de `AGENTS.md` 1 e 4 é violada (conferidas uma a uma; `FragCoord` não é comando). O
  princípio mais próximo é `architecture-plan.md` 2.1, itens 4 e 9, e a alternativa que ele pede (recusar) derruba os
  draws de quase todo programa com varying centroid. Forma exata existe, barata não: (i) varying extra com a posição de
  clip, interpolado no centroid (muda a interface entre estágios); (ii) baricêntricas centroid de
  `VK_KHR_fragment_shader_barycentric` mais as derivadas de tela de `FragCoord.zw` (hipótese, não testada; depende de
  extensão). Alternativa: o fechamento registra a decisão (5.8) com esse alcance, o motivo de não recusar e as duas
  formas como saída se a borda sob MSAA aparecer.
- **[D] O5-D2 (contador e linha de log):** (1) o projeto já tem o limitador "os 32 primeiros, depois um a cada 1024, com
  o total" (`shader_cache.cpp`, `NoteRejectionEvent` e `rejected_native_shaders`; `vk_rasterizer.cpp`;
  `kepler_compute.cpp`); "8 e 256" seria mais uma variante. (2) "O estágio" é sempre fragmento; informa mais o contador
  separado em leituras de `PositionW` (quase sempre o cancelamento, exato por O5-D1) e as demais (X, Y, Z, `PointCoord`:
  concessão de fato). (3) O contador no `EmitContext` é coerente com o backend (`uses_nonuniform_*`, lidos por
  `SetupCapabilities`) e o harness o observa (medido: campo público lido pela sonda). A metade do `EmitSPIRV` (soma,
  limitador, linha) não tem teste na nuvem: o harness de interpolação não liga `emit_spirv.cpp`, e o
  `native-hmma-harness`, que o compila e executa (`measure.cpp` chama `EmitSPIRV`), liga sem o logger e falta em
  "Medidas". Alternativa: usar o limitador existente, dividir o contador, rodar o `native-hmma-harness` e dizer na
  entrega que só o log do Windows confirma a linha.
- **[D] O5-D3 (recusa fora do fragmento sem guarda):** o rascunho diz "no fragmento", mas não põe em "Não muda" a recusa
  "Centroid interpolation outside a floating-point fragment input" nem a testa. Com o ramo de builtin antes dessa
  checagem (a ordem do braço P, `aa6cfdb`), a leitura centroid de posição em vértice, geometria ou tessellation, e a de
  `TessCoord`, vira carga contada, e todos os casos propostos passam (medido na sonda). Alternativa: checagem de estágio
  antes do ramo de builtin, dita em "Não muda", com `REQUIRE_THROWS` e a mutação da ordem; o contexto do harness monta
  `VertexB`, `Geometry` e `TessellationEval` (medido: 1 caso / 10 asserções).
- **[D] O5-D4 (rodada no Windows e dispensa do A/B):** (1) a primeira partida do Ocarina deve manter o `vulkan.bin` que
  o usuário já tem, sem apagar: é a reprodução direta de O0.17 (queda em `LoadDiskResources`); "a segunda com o cache
  feito" sugere apagar antes. (2) "Chega à cena 3D" depende do travamento depois do save (O0.18.3), que é outro defeito:
  o critério do O5 é a carga completa nas duas partidas, sem violação de acesso em `nvoglv64.dll`, e a linha no log.
  (3) Anotar o total da linha por jogo: 0 no FE, no Bananza e no Pokopia quer dizer SPIR-V igual ao de antes (medido:
  `center-smooth` e `center-flat` idênticos byte a byte com e sem a correção local) e é o que sustenta dispensar o A/B
  (`AGENTS.md` 4); total maior que 0 põe o jogo na próxima medição. (4) 5.10: no caminho comum fica um desvio por leitura
  de atributo emitida e uma comparação por módulo, só na tradução. Alternativa: escrever os quatro pontos no fechamento.
- **[D] O5-D5 (o que o conserto desatualiza):** `tools/native-interpolation-harness/mutants.py` (o padrão de
  `ipa-backend-centroid-load-dropped` precisa continuar casando uma vez; as mutações novas entram ali, não à mão); o nome
  do caso, "preserves generic and reciprocal W locations", passa a dizer o contrário do que ele afirma (medido: o caso
  atual exige o defeito e falha com a correção em `sampled.size()`, 1 contra 2); `native-shader-gaps.md` S10.1 ("Vulkan
  emite `OpInterpolateAtCentroid`, inclusive para FragCoord.w") vira conclusão retirada (5.4); os caminhos afetados
  incluem o OpenGL com SPIR-V (`gl_shader_cache.cpp` chama `EmitSPIRV`), e GLSL e GLASM seguem recusando o que o SPIR-V
  passa a aproximar. Alternativa: listar no fechamento e no prompt.
- **[D] O5-D6 (graus):** a inclusão do `PointCoord` não tem grau: a frase citada da especificação é só do `FragCoord`, e
  o braço P o deixou na função, então não há rodada a favor nem contra. A justificativa de classe é verificada na fonte
  do glslang: ele recusa `interpolateAt*` sobre o que não for entrada do usuário (`ParseHelper.cpp`, "first argument must
  be an interpolant"; `gl_FragCoord` e `gl_PointCoord` têm classe própria, `EvqFragCoord` e `EvqPointCoord`, em
  `BaseTypes.h`), então nenhum compilador de referência emite essa forma para nenhum dos dois. O risco
  (b) é menor do que o rascunho diz: para `interpolateAtCentroid(v.x)` o glslang emite exatamente o ponteiro de
  componente (um componente é `EOpIndexDirect`; só `EOpVectorSwizzle` é invertido, `GlslangToSpv.cpp`). O0.18.4 omite da
  lista da reversão `policy_registry.h` (dois nomes observados) e a chamada de contador nos rasterizadores; a conclusão
  não muda. Alternativa: pôr esses graus no fechamento.
- **Fora do diff:** (1) [D] `clip_distance_written` é `static` em `spirv_emit_context.h`, uma cópia por unidade de
  tradução: `EmitSetAttribute` marca a sua, e o prólogo (`emit_spirv_special.cpp`) lê outra, sempre vazia; a cópia
  marcada é escrita sem sincronização pelas threads que traduzem (corrida de dados, 5.2). O resultado não muda (os zeros
  do prólogo vêm antes dos stores do programa). Preexistente (`1098cea`) e independente; achado ao ler o cabeçalho onde
  entra o contador novo. (2) [D] O frontend Ampere direto (`ops_attr.cpp`, `Visitor::IPA`; só com `EDEN_NATIVE_FRONTEND`)
  lê centroid como centro para todo atributo, genéricos inclusive, sem contador nem log; achado por busca de "centroid".
  Os dois ficam como pedido ao planejador.

**Rodou:** `native-interpolation-harness/run.sh` em `97d644a` sem mudança, como base da sonda: 2 casos / 539 asserções e
quatro módulos no `spirv-val --target-env vulkan1.0` (confere com S10.1). Sonda nova, motivada pela cláusula condicional
do `PointCoord` e pela ordem do braço P: correção mínima aplicada no ambiente (2 arquivos, não commitada) e 3 casos
(asserções do rascunho; `PointCoord`; estágio) contra 10 variantes do emissor. Com a correção: 3 casos / 788 asserções,
seis módulos aceitos pelo `spirv-val`. Sem o ramo novo (igual ao `dev`): caem os dois primeiros casos. Mutações do
rascunho: 3 de 3 derrubadas por asserção. `PointCoord` deixado na função: só cai o caso do `PointCoord`. Checagem de
estágio depois do ramo: só cai o caso de estágio. Genérico em `OpLoad` (duas formas) e contador contando `Default`:
caem. O `native_interpolation.cpp` atual contra a correção: 1 asserção falha (sem ela, 2 casos / 535). `cmp` dos módulos
com e sem a correção. Leitura de `Vulkan-Docs`, `SPIRV-Tools` e glslang por `raw.githubusercontent.com`.
**Não rodou:** `mutants.py` do harness e os casos de IR do `ir_suite.sh` (código de S10 sem mudança, relatados em S10.1
e S10.5); sanitizers (a sonda confere a forma do módulo, sem suspeita de memória); `msvc-check` (nenhum código
commitado); `native-hmma-harness` (a correção local não tocou `emit_spirv.cpp`); driver, jogo e `tests.exe` (Windows).
O Sirit v1.0.5 veio arquivo a arquivo pela tag (o proxy recusa o arquivo compactado), sem conferir o hash do
`cpmfile.json`; `spirv-val` 2025.1 do `apt`.

### O1.3 Entrega K1 (codador, 2026-11-08; base `0e1980b`)

Produção `a140e7d`; testes/harness `029ca23`. Implementação disponível para o build do usuário,
com os gates Windows abaixo ainda **não executados**. K1 continua hipótese forte do bloqueio do Ocarina;
não se declarou boot corrigido nem validação do scheduler com o harness puro.

**Passo 0, antes de editar código: ABI confirmado por fonte externa acessível.** Atmosphère, revisão
[`6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138`](https://github.com/Atmosphere-NX/Atmosphere/tree/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138):
- [`svc_types_common.hpp:276`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libvapours/include/vapours/svc/svc_types_common.hpp#L276):
  `ArbitrationType_WaitIfEqual64 = 3`.
- [`svc_definition_macro.hpp:70`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libvapours/include/vapours/svc/svc_definition_macro.hpp#L70):
  `HANDLER(0x34, Result, WaitForAddress, ... INPUT(int64_t, value), INPUT(int64_t, timeout_ns))`.
- [`kern_svc_address_arbiter.cpp:95-106`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libmesosphere/source/svc/kern_svc_address_arbiter.cpp#L95):
  **ambos** `WaitForAddress64` e `WaitForAddress64From32` recebem `int64_t value` e encaminham
  `WaitForAddress(address, arb_type, value, timeout_ns)` sem recusa do tipo 3 no segundo.
- [`svc_codegen_impl_layout.hpp`](https://github.com/Atmosphere-NX/Atmosphere/blob/6bfe5b8b26dd3fa1b5d739fda75cd501bfd23138/libraries/libvapours/include/vapours/svc/codegen/impl/svc_codegen_impl_layout.hpp):
  `ProcedureLayout::ProcessArgument` alinha o inteiro de 8 bytes ao par, e `SvcInvocationLayout` conserva
  os argumentos em registradores e aloca os da pilha nos primeiros registradores livres. Para esta assinatura:
  lp64 X0 endereço, W1 tipo, X2 valor, X3 timeout; ilp32 R0 endereço, R1 tipo, R2/R3 valor baixo/alto,
  R4/R5 timeout baixo/alto. Ambos são inteiros com sinal de 64 bits. Isso ativa a ampliação dos dois wrappers
  já autorizada em O1.2 passo 0, sem contradizer o fechamento.
- Corroboração independente: [libnx `svc.h`](https://github.com/switchbrew/libnx/blob/master/nx/include/switch/kernel/svc.h),
  consultado nesta sessão: `ArbitrationType_WaitIfEqual64 = 3` com comentário
  `Wait if the 64-bit value is equal to argument`, e
  `Result svcWaitForAddress(void *address, u32 arb_type, s64 value, s64 timeout);`.

**Mudança e escolhas locais.** Enum/validador/cadeia SVC/processo/árbitro ampliados. Helpers puros em
`address_arbiter_contract.h` são usados pela produção para alinhamento, comparação e leitura validada;
0/1/2 continuam usando o low word interpretado como s32, inclusive no decremento. Tipo 3 lê 8 bytes
validados sob a trava e conserva o mesmo protocolo de espera do tipo 2. SignalToAddress não mudou.
`virtual_address_range.h` é o laço usado por Memory, recusa volta antes de consultar páginas e evita
incremento com volta na última página. Preserva inclusive o comportamento antigo de tamanho zero:
base alinhada não consulta página; base desalinhada consulta a página da base. Não se fabricou leitura
alinhada de 8 bytes cruzando página; o caso multipágina pertence ao helper de faixa.

Não se executou o gerador sobre a árvore. Só definição e wrappers/protótipos correspondentes foram editados.
Conferência por importação isolada da definição (sem chamar main): linhas pretendidas dos dois wrappers
coincidem com as versionadas. O bug existente de `emit_lines` stringificar uma lista impediu uma comparação
literal inicial; a conferência comparou os elementos dessa lista, sem alterar o gerador fora da assinatura.
A dessincronia geral permanece aberta.

**Ambiente.** `dev` atualizado em `0e1980b`; clone não raso. Apt recusado por falta de permissão, sem
escalada: dependências oficiais em `/tmp/vibeden-deps` conforme lote 3: Catch2 3.7.1 amalgamado,
Boost 1.83 (inclui unordered_flat_map), fmt 10.1.1 dos .deb Debian extraídos; Python 3 existente.
Biblioteca Catch2 compilada O2, sem instrumentação; helpers e testes instrumentados nos builds sanitizer.
Todos os scripts Python invocados com `python3 -I`; executor comum inalterado.

**Executado na nuvem, saída 0, contagens lidas.**
- `sh tools/address-arbiter-harness/run.sh`: O2 e ASan+UBSan, sementes 1/11/12 por build.
  Cada rodada: **5 casos / 44 asserções** dos helpers + **2 casos / 20 asserções** dos wrappers.
  A extração dos wrappers compila exatamente GetArg/SetArg/Convert e os dois corpos reais, com interceptação
  apenas da chamada SVC seguinte; não compila svc.cpp inteiro nem testa scheduler/leitura real do kernel.
- `python3 -I tools/address-arbiter-harness/mutants.py`, `range`, `wrappers`:
  controles comuns **10/10** em cada comando, protocolo Catch2 fixed42; baseline **0/5**, **0/5**, **0/2**.
  **8/8 mutações compiladas e derrubadas por CHECK/REQUIRE**, uma combinação por mutante:

| Mutação | Caso que derrubou |
| --- | --- |
| Comparar low32 no tipo 3 | K1 equality includes both halves and the sign bit |
| Alinhar tipo 3 a 4 | K1 alignment is eight bytes only for type three |
| Legado igualdade em 64 | K1 legacy types compare signed low words |
| Legado menor-que em 64 | K1 legacy types compare signed low words |
| Ler faixa inválida | K1 invalid user range never reads memory |
| Aceitar faixa com volta | K1 virtual range checks every page and rejects wrap |
| Truncar X2 no corpo real | K1 real lp64 wrapper preserves X2 and timeout |
| Apagar metade R3 no corpo real | K1 real ilp32 wrapper gathers value r2 r3 and timeout r4 r5 |

Mutações em cópias/extratos; fonte restaurada por construção, não se reutilizou binário de compilação falha.
Uma tentativa inicial de ligar Catch2 duplicou main (0 casos); corrigido o empacotamento em /tmp e repetida
inteiramente a rodada. O primeiro build dos mutantes de wrapper recusou warnings preexistentes de parâmetros
não usados em result.h; o runner usa a mesma supressão da suíte para esse teste e a rodada completa passou.
ASan com `ASAN_OPTIONS=detect_leaks=0`; **vazamento não validado**. TSan não executado: os testes Linux deste
item são puros e não exercitam o scheduler.

**Só Windows, sem alegar execução.** `tests.exe "[k1],[k1-wrapper],[k1-kernel]"`: os dois casos de wrapper
compilam o corpo real de svc.cpp e interceptam só o destino SVC; o caso opt-in de kernel inicializa System,
usa os host processes/threads existentes e uma página de teste, e verifica high bits diferentes, timeout zero,
positivo, infinito/sinal, término, alinhamento, faixa inválida e regressão do tipo 2. Esse caso ainda não foi
compilado/executado nem teve sua sensibilidade a mutantes confirmada no Windows; não conta na cobertura medida.
As contagens 5+2 acima não incluem esse caso. Repetir os mutantes no alvo reconstruído confirma a integração
além do extrato. Nenhuma nova propriedade de dono/thread foi introduzida na produção.

Não se compilou na nuvem: `core/memory.cpp`, `core/hle/kernel/svc.cpp`,
`svc/svc_address_arbiter.cpp`, `k_address_arbiter.cpp`, nem os consumidores do `k_process.h` e o teste de kernel.
Também não se compilou o resto do emulador listado no AGENTS 6. Primeira compilação completa é MSVC.
Após build/testes: Ocarina com log/estatística, uma abertura de FE e Bananza; sem A/B por não ser caminho quente.
Se persistir 0xF001, identificar a SVC com Kernel_SVC:Trace. Nenhum jogo rodou na nuvem.

**Ajuste do fixture antes do build:** `e99ae16` mantém uma referência explícita ao KThread
antes de publicar seu ponteiro ao observador e só a solta após join. Sem isso, o callback poderia terminar,
a referência de RunOnHostCoreThread cair e o observador consultar um ponteiro já liberado. Escolha local de
lifetime do teste, sem mudar contrato de produção. O caso continua não compilado/executado na nuvem por AGENTS 6.

### O1.4 Revisão do diff K1 (revisor, 2026-11-08, árvore `cd25fdd`)

**Veredito: diff aprovado por leitura, sem [B]; validação Windows pendente.** Recorte: `a140e7d`,
`029ca23`, `e99ae16` contra O1.2, com o relato O1.3. Não é confirmação da causa nem do avanço do boot.
**Todos os bloqueantes desta parte: nenhum.** Referências abaixo relativas à raiz; verificado significa leitura.

- **[D] Fidelidade e ABI conferidos no código local.** Enum/validador aceitam 3; gerador e três declarações SVC
  usam s64. Os corpos reais preservam X2/X3 e reúnem R2/R3 e R4/R5, respectivamente
  (`src/core/hle/kernel/svc.cpp:504-517,1643-1649`; `tools/svc_generator.py:63`). Isso é coerente com os trechos e
  a fonte fixa do Atmosphère registrados em O1.3; não reconsultei a fonte externa nesta revisão. A ampliação do
  ABI de 32 bits estava expressamente autorizada em O1.2 passo 0. `Low32` preserva os bits baixos como s32;
  igualdade e menor-que antigos, inclusive o teste anterior ao decremento, usam esse helper. SignalToAddress não
  mudou (`address_arbiter_contract.h:10-25`; `k_address_arbiter.cpp:60,290,338`). A dessincronia geral do gerador
  continua aberta; não é justificativa para regenerar o resto neste item.
- **[D] Espera e memória fiéis ao fechamento; integração ainda não medida.** O tipo 3 valida oito bytes antes de
  Read64 e mantém leitura/comparação/inserção/BeginWait sob KScopedSchedulerLockAndSleep, com a mesma fila,
  cancelamento e timer do tipo 2 (`k_address_arbiter.cpp:35-41,363-409`). O helper de faixa usado por Memory
  recusa a soma circular antes de consultar páginas, preserva a faixa vazia e não incrementa além da última
  página (`src/core/virtual_address_range.h:12-27`; `src/core/memory.cpp:920-922`). Não muda o helper antigo de
  leitura de 32 bits nem adiciona política por jogo.
- **[D] Cobertura e limites do fixture.** Os cinco casos puros usam os helpers de produção; os dois casos de
  transporte incluem os corpos reais, não um decoder refeito. Extração e oito padrões de mutação conferidos
  por leitura; 5/44 + 2/20 e oito kills são resultados do codador, não execuções desta revisão. `e99ae16` abre a
  referência antes de publicar o KThread e a fecha após join, coerente com o Close do wrapper host
  (`src/tests/core/address_arbiter_kernel.cpp:56-88`; `src/core/hle/kernel/kernel.cpp:1046-1074`). O teste positivo
  só observa a saída da fila depois de retornar; sozinho não prova que chegou a enfileirar antes de vencer o
  prazo, apesar do comentário em `:49`. Os casos infinitos observam o enfileiramento para sinal/término. O caso
  inteiro de kernel segue não compilado/não executado: não contar sua existência como validação do scheduler
  nem suas mutações como feitas. Confirmar os gates de O1.3 no Windows, inclusive o caso opt-in explícito.

**Verificação:** somente leitura do diff, relato, auditoria A1/critérios, estudo K1, arquitetura 2.2/2.3 e
cadeia adjacente SVC/processo/árbitro/memória/host threads. Sem suspeita que justificasse teste profundo;
nenhum build, harness, sonda, mutação, sanitizer, consulta externa, MSVC, jogo ou A/B executado. Diff check
documental limpo. Mantidos build/tests.exe, Ocarina com log/estatística e boot de FE/Bananza; se persistir
0xF001, identificar a SVC conforme O1.2. Aceite estático separado desses gates.

### O1.5 Pedido: o teste de integração do K1 não compila (planejador, 2026-11-09; classe localizada)

**Problema (verificado por leitura, achado pelo `tools/msvc-check`):** `src/tests/core/address_arbiter_kernel.cpp:38` e `:92`
chamam `table.entries[1].Store(...)`. O `Store` é não const (`src/common/page_table.h:99`) e o `SparseLargeVector` só expõe
`operator[]` const (`src/common/sparse_large_vector.h:155`). É erro em qualquer compilador, não só no MSVC: o arquivo (`029ca23`,
`e99ae16`) nunca foi compilado; a aprovação de O1.4 foi por leitura. O `tests.exe` do próximo lote Windows quebra aqui.

**O que fazer:** escrever as entradas da tabela pela mesma via que a produção usa (`CommitRegion` e acesso mutável, como em
`src/core/memory.cpp:110` e `:256`), sem mudar `sparse_large_vector.h` nem `page_table.h`. A forma é decisão local do codador,
registrada na entrega. Se só der para corrigir mudando a interface do `SparseLargeVector`, pare e reporte: aí é outra classe.

**Verificar:** compilar o arquivo e rodar os casos dele na nuvem se der (dizer quantos e se algum depende do que a nuvem não liga);
se não der, dizer o que impede. Mutação: um caso de O1.3 que deveria cair com a produção do K1 desfeita (`a140e7d`) ou com uma
mutação equivalente cai de fato depois da correção. `sh tools/msvc-check/run.sh <commit do prompt>` com 0 achados. Procurar o
mesmo padrão (`entries[...]` seguido de escrita) nos outros testes e listar, sem corrigir o que estiver fora deste arquivo.

**Não fazer:** mexer na produção do K1 nem nos outros testes. **Parar** na entrega, com relato O1.6 neste arquivo e a linha no
`validation-log.md`.

### O1c.1 Notas da entrega (codador, 2026-11-08; base `8ea9f61`)

**Forma:** **adaptação própria, uma passada; o port integral do Eglantine não foi preciso.** Referência: Eglantine
`78743f3`, `nx2_audio_device_manager.h` (lido, nenhuma linha colada em bloco). Os fatos de protocolo (ids de comando,
layouts, offsets do anel, bloco de propriedades, números de tipo de amostra) vêm de lá e estão citados no cabeçalho dos
dois arquivos; o resto é nosso. Hashes: `3798531` (parte pura, teste, harness), `d4798f2` (serviços, `audio.cpp`, CMake).
O `aud:u` local, o kernel e o `INativeAudioManager` **não foram tocados**; o serviço vazio de `dca637e`
(`IAudioDmgManager`) foi removido.

**Arquivos:** `nx2_sysmix_ring.h` (puro: anel, checagens, conversão PCM, bloco de propriedades; sem tipos do core),
`nx2_audio_services.h` (objetos IPC, eventos, timer, sink), `audio.cpp` (cria a lista de streams e registra
`auddmg:u` e `audsmx:u` depois do `aud:u`).

**Comandos implementados (todos os da referência; o resto fica sem handler e cai em `ReportUnimplementedFunction`):**
- `auddmg:u`: 0 (devolve o gerenciador). Gerenciador: 0, 100, 300, 401, 500, 700, 800.
- `audsmx:u`: 0 (sessão de usuário). Sessão: 1 `CreateStream`, 2 `EngageStreams`, 3 `DisengageStreams`.
  Stream: 0 a 12 (open, close, estado, ganho lido/definido, eventos de estado e de dados, clock, prime, purge, rename).

**Suposições da referência, mantidas e marcadas como tal no código:** nomes de comando `OpenVirtualDeviceManager`,
`OpenUserSession` e o do 500; o formato em 300 não é inspecionado (sempre "suportado"); tipo de amostra 2 = PCM16 e
5 = float32, outros tipos drenam em silêncio; flag de abertura bit 0 move os dados em 0x80; rampa do comando 4, `ClockStream`
(9) e `RenameStream` (12) aceitos e ignorados; prime/purge (10, 11) devolvem o pedido; campos 0x100 = 3 e 0x104 = 2 do
bloco de propriedades; um único dispositivo virtual estéreo a 48 kHz (o Vibeden só tem uma saída).

**Pontos de contrato e o que mudou em relação à referência:**
- **Lista de streams:** pertence ao `LoopProcess` e é passada aos dois serviços; a referência usava um `static` de
  processo (uma segunda emulação no mesmo processo herdaria streams e eventos mortos).
- **Travas:** todo acesso a stream, evento e stream do sink é sob `list.mutex`; o timer pega a mesma trava. O destrutor
  da sessão de stream tira o stream da lista e fecha os eventos sob a trava, então o timer nunca vê evento fechado.
- **Timer:** um evento em loop de 5 ms no core timing, por sessão do `audsmx:u`; o destrutor da sessão usa
  `UnscheduleEvent` (espera por padrão) antes de a lambda perder `&system`.
- **Memória do jogo:** `CreateStream` agora recusa (`ResultInvalidArgument`, log de erro) buffer com volta de endereço,
  sem espaço para os dois índices (0x1008), com endereço não alinhado a 4 ou fora de faixa mapeada; `OpenStream` exige o
  anel inteiro (`frames + 1` posições) dentro do buffer. A referência confiava no jogo. O alinhamento de 4 KiB que a
  referência documenta **não** é imposto (recusar uma chamada real do jogo pararia o boot e nada depende dele).
- **Nada em silêncio:** engage/attach/detach de id desconhecido, lista de dispositivos com buffer pequeno, índices do anel
  fora da faixa (uma vez por stream) e formato sem saída de som viram linha de log.
- **Id de stream:** nunca 0 (volta do contador).
- **Fica como na referência:** o timer só aposenta quadros devidos quando o anel está vazio (underrun toca silêncio); com
  o sink com 8 buffers na fila a drenagem pula o tick; remapeamento ou desmapeamento da memória depois do `CreateStream`
  não é revalidado a cada tick (a leitura inválida da `Memory` loga e devolve zero).

**Verificado na nuvem:** `sh tools/nx2-audio-harness/run.sh`: `-O2` e ASan+UBSan, ordem declarada e aleatória
(sementes 11 e 12), **13 casos / 56 asserções por rodada, 6 rodadas, saída 0**. `sh tools/nx2-audio-harness/mutants.sh`:
**20 mutações de `nx2_sysmix_ring.h`, todas derrubam pelo menos um caso** (cada caso é rodado sozinho; a coluna lista o
caso), controle sem mutação 0 casos. Vazamento não medido.
**Sintaxe do `nx2_audio_services.h`:** `g++ -fsyntax-only` com o `fmt` 9 da nuvem só acusa o `LOG_*` (`logging.h:92`, exige
`fmt` >= 10), 63 erros todos dessa linha; nenhum outro erro no header. `audio.cpp` não passa nem na sintaxe (falta `opus.h`).

**Não compila/roda na nuvem (para o Windows):** `nx2_audio_services.h` e `audio.cpp` (ffmpeg/opus/Vulkan/MSVC), o novo
`src/tests/core/nx2_sysmix_ring.cpp` dentro do `tests.exe` (está no `src/tests/CMakeLists.txt`; na nuvem só pelo harness).

**Validação no Windows:** build; `tests.exe "[nx2-audio]"`; Ocarina até onde chegar, com `Service_Audio` no log
(`stream N ... open`, `attach stream`, `output active`, `ListVirtualOutputDevices`) e os comandos desconhecidos, que
aparecem como `Unknown / unimplemented ... port='auddmg:u'` ou `'audsmx:u'`; com áudio se tocar; FE e Bananza
abrindo (o `aud:u` deles não muda). Se o jogo parar no `auddmg:u` de novo, o log diz o comando.


<!-- moved from docs/ocarina-plan.md -->

### O0.13.9 Lista de eventos do quadro #819 e a causa provável: teto de 8 MiB do ponteiro nativo (planejador, 2026-11-09)

Fonte: `events.csv` exportado do Nsight (295 eventos). Verificado na lista:
- **Entrada do vídeo inteira:** eventos 31 e 34 são `vkCmdCopyBufferToImage` do NV12 (luma 1920 × 1080 e croma 960 × 540, uma região
  cada, imagem toda). O serviço de vídeo entrega o quadro completo; E1 (layout NV12) e a gravação da CPU ficam sem evidência contra.
- **Cadeia de compute** (eventos 44–129): `60×270`, **`900`** (= 60 × 15 tiles: é o `bd700`, como no S7.1), `720`, `97`, `70`, `60`,
  `60`, `85`, `8100`, `720`, `5400`, `80×180` (2560 × 1440 em grupos 32 × 8, a escala para 1440p). Depois os draws 161 e 184; o 184
  amostra a imagem `…a06d0` (2560 × 1440, `B10G11R11_UFLOAT`). O render pass 25 limpa o framebuffer 2560 × 1440 (`…541d0`).

**Causa provável (cálculo, fecha com três números independentes):**
- O `bd700` grava por `STG` com passo de linha **`0x3c00` = 15.360 = 1920 × 8 B** (RGBA16F) e **`0x10E000` por linha de tiles** (= 72 × 0x3c00;
  medido pelo codador no IR, S7.1). O buffer de saída tem 1080 × 15.360 = **15,8 MiB**.
- O binding de ponteiro nativo é limitado a **8 MiB** (`storage_buffer_size.h:17`; `buffer_cache.h:2426-2432`). Gravações além do
  binding são descartadas pelo Vulkan sem erro. 8 MiB / 15.360 = **546 linhas** de 1080 = **50,6%** gravadas, 49,4% perdidas.
- A borda medida fica em ~51% (±1%) e **dentro** da linha 7 de tiles (504–576) que o S7.1 apontou: 546 cai nela. A metade perdida
  aparece em cima porque o vídeo é desenhado com o eixo vertical invertido (hipótese; a conta independe do lado).
- Com os três programas recusados (`85d624a`) nada gravava nesse buffer e a imagem ficava certa (por outro caminho do jogo, não
  investigado).
O estudo já tinha apontado o mesmo teto (`ocarina-lichii-adaptation-study.md` 3, Lichii `b7219542`, "alcance de pools").
Também é falha silenciosa (AGENTS 5.1): o recorte do binding não deixa linha nem contador.

**Experimento para confirmar (usuário, braço `Pai`, só local):** trocar `8 * 1024 * 1024` por `32 * 1024 * 1024` em
`storage_buffer_size.h:17`, compilar e abrir a tela de título. Faixa some: causa confirmada. Não vai ao `dev`: o conserto é
**contrato de cache** (dimensionar o binding nativo pela faixa mapeada e pelo limite do dispositivo, com custo de faixa marcada como
escrita, downloads e rastreio), desenho próprio a seguir, com linha de log quando o recorte acontecer.

### O0.13.10 Confirmado: o teto de 8 MiB é a causa da faixa (usuário, 2026-11-09)

Braço `Pai` local = `dev` com `storage_buffer_size.h:17` a 32 MiB: **a faixa preta sumiu** na tela de título (relato do usuário,
uma rodada; build local, fora do git). Causa da metade preta: o binding de ponteiro nativo recortado a 8 MiB descarta as gravações do
`bd700` além da linha 546 (O0.13.9). **S7 fechado quanto à causa**; o tradutor (S5, `0x4a4`) estava certo e só tornou o defeito
visível ao deixar os programas rodarem. **O1h sem destino** (a chave não é mais necessária; não implementar).

**Por que só apareceu depois do S5:** o teto existia antes; nenhum programa que rodava gravava mais de 8 MiB por ponteiro nesse
caminho, porque os três eram recusados e o dispatch pulado. Com eles pulados a imagem ficava inteira por um caminho do jogo que não
depende do buffer do `bd700` (**hipótese**: o jogo cai na exibição direta do quadro quando a cadeia não produz resultado; não
verificado). Defeito latente exposto por uma correção correta, como prevê AGENTS 8 (primeira divergência).

**Próximo:** desenho de contrato do binding de ponteiro nativo (planejador escreve o rascunho em `gpu-contract-inventory.md`):
tamanho pela faixa mapeada e contígua e pelo limite do dispositivo, custo de faixa marcada como escrita, linha de log/contador quando
houver recorte (hoje silencioso, AGENTS 5.1), testes e A/B (FE, Bananza, Ocarina).

### O0.13.11 Grau do S7.1 corrigido (planejador, 2026-11-09; parecer `7c008dc`, S7-B1)

O "128/128" do `c2f00` e a conferência de ponteiros de S7.1 **não valem como evidência**: o comparador da sonda
(`tools/native-s7-probe/s7_probe.cpp:258-285`) não confere destino nem cardinalidade (o revisor reproduziu permutação e store extra
passando). Retirado como prova de tradução correta. A causa da faixa (O0.13.10) tem evidência independente e não muda. A sonda só
volta a ser usada depois de corrigida (destino e valor por saída, cardinalidade, mutações de permutar/omitir/duplicar store).

### O0.14 Rodada em `3151150`: fechamento ao carregar o save da floresta (usuário roda, planejador analisa; 2026-11-09)

Build `3151150` (S10.1 + 7.9.3 + C1/C2; **sem** o S10.2, que entrou depois em `6363d85`). Log `20261109-075805_Main_ocarina_3151150`.
- **Encerramento abrupto** em ~76 s, ao carregar o autosave da Kokiri Forest: o log para no meio da carga, sem `Critical` nem
  mensagem de saída, e sem CSV de quadros (verificado). É queda do processo (provável violação de acesso); o log não diz onde.
- Antes da queda, já registrado (verificado): `Native graphics draw failed; refusing submission completion` (1024 até 74,9 s),
  `CreateComputePipeline: Failed to track indirect branch is not implemented` (72,7 s), `Unmapped Device ReadBlock` em faixas de 17 e
  5 páginas (73,0 s; o mesmo aberto de `handoff-planner.md` 6, preexistente), 401 avisos `Storage buffer failed to track`, e um shader
  de compute ainda recusado por sombra `0x827` (resolvido no S10.2). Nenhum desses é causa demonstrada da queda.
- **7.9 em uso (medido, uma rodada):** recortes 0; na abertura com vídeo, ~4 mil bindings nativos/s, ~19 MiB cada, "escritos" ~14,5 GiB/s
  marcados; **downloads postos e copiados 0,00 MiB/s** (o filtro de `cpu_read_ranges` do caminho de Switch 2 segurou tudo). A tela de
  título rodou a 53–60 FPS. Custo da marcação ainda não isolado: o A/B do 7.9 continua pendente.
- **Próxima rodada:** no `6363d85` (S10.2), com captura de queda do Windows (minidump via WER `LocalDumps`) para ter a pilha.

### O0.16 Rodada em `b7453ec` (S10.2 completo; usuário, 2026-11-09; `20261109-082455_Main_ocarina_b7453ec`)

Verificado: 58 FPS até o save; depois quadros de **2 a 17 s** (0,2 FPS) e 21 `Native compute pipeline unavailable`, coerente com a compilação
do compute gigante (O0.15). Recusas restantes: barreira com cancelamento (2), amostragem bindless 2D (1, vai ao S12), ISBERD de task/mesh (1).
Também: `format_lookup_table.cpp:279` assert para formato 0 com componentes 2/2/2/2 (3 vezes) e `IGeneralService` comando 101 sem
implementação (porta `IGeneralService`, cmd_buf `…0x49434653`). Não analisados ainda.

### O0.17 Rodada em `fc6d5b8` (lote completo; usuário, 2026-11-09; `20261109-170923_Main_base_fc6d5b8`)

Verificado nos dois logs (`20261109-170923` e `20261109-171301`, ambos `fc6d5b8`, Release, NVIDIA 610.88): o jogo lê o cache de
pipelines em disco (905 entradas) e emite **exatamente 401** avisos `Storage buffer failed to track` no primeiro segundo da carga; depois
o log fica em silêncio até o usuário fechar (sem `[Policy]`, sem CSV). **Não é queda: é travamento na carga de shaders** (relato do
usuário: na primeira vez a barra parou em 904/905; na segunda, no meio). A carga é paralela (7 workers, `vk_pipeline_cache.cpp:388`),
então a barra para onde os outros terminam e um pipeline não termina.

**Hipóteses (não verificadas):** (a) compilação muito lenta no driver de um programa pesado; com o S11 o HMMA vira uma função chamada
372 vezes, mas `DontInline` é só dica (`hmma-design.md` 3) e o driver pode inlinar de volta, dando os minutos de antes; (b) laço infinito ou
espera eterna no nosso tradutor ou numa espera nova do lote; (c) o compute gigante ainda é gerado inline por algum caminho.
**Para separar:** uso de CPU no Gerenciador de Tarefas enquanto trava (um núcleo cheio = compilando; perto de zero = espera ou
deadlock); esperar 10 minutos; uma partida sem o cache em disco; se precisar, o braço pai antes do S11 (`91e8ebc`, já previsto no A/B do S11).

### O0.18 Palpite para a queda do driver: centroid sobre componente (planejador, 2026-11-09; leitura rápida do código sobre `d94477a`, **hipótese**, nada rodado)

- **Palpite:** em `EmitGetAttribute` (`emit_spirv_context_get_set.cpp`, lambda `load`), o `OpInterpolateAtCentroid` recebe o
  ponteiro de **um componente** do atributo (o `AccessChain` de `AttrPointer` até o escalar). O `spirv-val` aceita; o GLSL não
  permite `interpolateAt*` sobre componente nem sobre builtin (O0.14.1 diz que o caminho alcança `FragCoord.w`). Um compilador
  de driver que assume as regras do GLSL pode cair em ponteiro nulo assim. Os 8 SPIR-V sem centroid de O0.15 eram uma amostra
  e não descartam isto.
- **Derruba:** a queda continuar com o centroid trocado por carga normal; ou o pipeline do dump não ter programa com centroid.
- **Teste rápido (braço local, não vai ao `dev`):** na lambda `load`, devolver sempre `OpLoad`; abrir o jogo com o cache de
  pipelines em disco apagado. Uma rodada isola a causa sem depender do dump.
- **Conserto elegante (se confirmar; classe localizada com desenho, muda a geração de código):** não usar a função. Quando
  todas as leituras de um atributo são centroid, decorar a variável de entrada com `Centroid`; com leitura mista, interpolar o
  vetor inteiro e extrair o componente; para builtin, recusar com motivo. Teste: o caso de `native-interpolation-harness`
  passa a conferir que não há `InterpolateAtCentroid` com ponteiro de componente.

### O0.18.1 Conferência e pedido do experimento (planejador, 2026-11-09)

**Conferido (verificado por leitura):** `emit_spirv_context_get_set.cpp:311-317` (lambda `load`) e `:347-355`: com `AttributeSample::Centroid`
num fragment shader, a leitura de `PositionX..W` passa ao `OpInterpolateAtCentroid` um ponteiro de componente de `input_position`, que no
fragment é o builtin `FragCoord`. Ajuste ao raciocínio de O0.18 (hipótese, de memória da especificação): o GLSL aceita seleção de
componente em `interpolateAt*` desde a 4.40, mas não aceita builtin como `gl_FragCoord`; o caminho mais estranho para um compilador de
driver é o **builtin**, não o componente.

**Pedido ao codador (experimento, fora do `dev`; classe: diagnóstico descartável, sem revisão, não é entrega):** no branch `tempo`, criado a
partir do `dev` atual, dois commits em sequência:
1. **Braço P:** só no caso `PositionX..W` de `EmitGetAttribute`, carga normal (`OpLoad`) mesmo com centroid; os genéricos ficam como estão.
   Uma linha de log `Warning`, limitada a uma vez por processo, dizendo que o experimento está ativo (para o log da rodada provar o braço).
2. **Braço G**, sobre o P: a lambda `load` devolve sempre `OpLoad` (nenhum `OpInterpolateAtCentroid`), com a mesma linha de log.
Cada commit compila (`msvc-check` sobre o diff) e diz no relato o hash. Sem teste novo (é um braço de rodada); não mexer em mais nada.
Relato curto aqui em O0.18.2 (no `dev`, só o doc): hashes do `tempo`, e o roteiro da rodada abaixo.

**Rodada do usuário:** `vibeden.ps1 pai -Commit <hash do braço P>`; apagar o cache de shaders do Ocarina (`user\shader\0400486024DEC000`,
guardando uma cópia); `run -Profile base -Tree Pai` até a cena 3D e o save. Se não cair: a causa é o builtin (o conserto vai com desenho
curto: posição centroid sem `InterpolateAt*`, genéricos com a decoração `Centroid` ou o vetor inteiro). Se cair: repetir com o braço G;
se G não cair, é o centroid nos genéricos; se G também cair, O0.18 fica retirado e o caminho volta ao dump (`key.unique_hashes`).

### O0.18.2 Relato do experimento (codador, 2026-11-09; branch `tempo` sobre `5762f71`; **não é entrega**, não vai ao `dev`)

**Publicado no branch `tempo-o018`** (autorizado pelo usuário para este experimento; o `origin/tempo`, com o braço A/B `ccbfeed`, não foi tocado): `aa6cfdb` (P) e `a61beda` (G) estão no remoto. Na rodada, `-Commit <hash>` aponta para esses hashes.

- **Braço P: `aa6cfdb`.** Só o caso `PositionX..W` de `EmitGetAttribute` usa `OpLoad` mesmo com centroid; os genéricos seguem com `OpInterpolateAtCentroid`.
- **Braço G: `a61beda`** (sobre P). A lambda `load` devolve sempre `OpLoad`: nenhum `OpInterpolateAtCentroid` sai.
- Os dois emitem, uma vez por processo, `O0.18.1 experiment ACTIVE (arm P|G): ...` em `Warning` (`Shader_SPIRV`): a linha do log da rodada prova o braço. Mexe em
  `emit_spirv_context_get_set.cpp` e em mais nada; sem teste novo. `msvc-check` sobre cada diff: `1 file(s): 1 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s)`.
  Nada foi compilado nem executado além disso (sem build do emulador, sem jogo).
- **Roteiro da rodada:** o de O0.18.1 acima (`vibeden.ps1 pai -Commit aa6cfdb`, apagar `user\shader\0400486024DEC000` guardando cópia, `run -Profile base -Tree Pai` até a cena 3D e o save;
  se cair, repetir com `a61beda`).

### O0.18.3 Rodada do braço P (usuário, 2026-11-09; `20261109-184610_Pai_base_aa6cfdb`, zip `vibeden-logs-20261109-185452`)

- **Medido (duas partidas no braço P, uma rodada cada):** o log confirma o braço (`O0.18.1 experiment ACTIVE (arm P)`, 13,37 s). Com o
  cache de shaders apagado, a abertura compilou tudo sem a queda do driver; na segunda partida, com o cache feito, a abertura foi normal
  (relato do usuário). A queda de O5 não se repetiu em duas partidas que antes caíam sempre na carga: **evidência forte, não prova**, de
  que a causa é o `OpInterpolateAtCentroid` sobre o builtin `FragCoord`. O braço G não foi preciso.
- **Novo: travamento total depois do save (verificado no log).** Até 127,4 s o jogo roda a 58-59 FPS (FrameStats #21). Aos 128,9-129,7 s:
  quatro `Native compute pipeline unavailable`, uma recusa por barreira com cancelamento e o ISBERD; o último log útil é de 129,76 s.
  Depois disso **nada** até o usuário fechar aos 208 s: nem o relatório de 4 s da thread de trás, nem FrameStats, nem SVC da CPU. Toda a
  emulação parou; o pânico de 208 s é efeito do fechamento forçado (`SetTerminateResult` no `ForceStop`). Em O0.16, antes do lote, o
  jogo seguia depois do save com quadros de 2 a 17 s. **Hipótese:** uma espera que nunca volta, introduzida pelo lote; a candidata é a
  espera forçada que agora espera de verdade (`3599d2e`, 7.5.18: alcance global) diante de trabalho recusado. **Para decidir:** um dump
  do processo travado (Gerenciador de Tarefas, "Criar arquivo de despejo") mostra onde cada thread está parada.
- O braço `a99d42c` (pai do lote 7.5, sem o braço P) caiu na carga dos shaders, como esperado: não serve para isolar o 7.5 no Ocarina.

### O0.19 Rascunho do conserto do O5: leitura centroid de builtin sem `InterpolateAt*` (planejador, 2026-11-10; sobre `8af284e`; classe localizada com desenho; espera revisão)

Desenho curto antes do codador (`AGENTS.md` 2): muda o SPIR-V gerado para todo programa nativo de fragmento com varying
centroid, em qualquer jogo.

- **Problema (verificado em `emit_spirv_context_get_set.cpp`, `EmitGetAttribute`, lambda `load`):** com
  `IR::AttributeSample::Centroid` o backend SPIR-V emite `OpInterpolateAtCentroid` sobre um ponteiro de componente. Para
  `PositionX..W` esse ponteiro é uma cadeia de acesso em `ctx.input_position`, que no estágio de fragmento é a variável do
  builtin `FragCoord` (`spirv_emit_context.cpp`, `DefineInputs`); para `PointSpriteS/T`, em `ctx.point_coord` (builtin
  `PointCoord`). Toda leitura centroid de um varying com perspectiva lê também `PositionW` com a mesma amostragem
  (`load_store_attribute.cpp`, `IPA`, "Cancelling perspective"), então quase todo programa com varying centroid chega aqui.
- **Por que é defeito nosso e não só do driver (verificado na fonte da especificação do Vulkan, `Vulkan-Docs`
  `chapters/interfaces.adoc`, `FragCoord`):** "The Centroid interpolation decoration is ignored, but allowed, on FragCoord"; o
  `FragCoord` só existe no centro do fragmento, ou na amostra com sample shading. Não há `FragCoord` centroid no Vulkan, e o
  `spirv-val` não recusa a forma (confere só ponteiro, classe `Input` e tipo: `SPIRV-Tools`, `validate_extensions.cpp`,
  `GLSLstd450InterpolateAtCentroid`). O backend GLSL já recusa os dois builtins (`emit_glsl_context_get_set.cpp`).
- **Evidência de que é a causa da queda (medido, O0.18.3):** com a leitura de posição trocada por `OpLoad` (braço P,
  `aa6cfdb`) a queda do driver na carga não se repetiu em duas partidas que antes caíam sempre. Forte, não prova.
- **Mecanismo:**
  1. Em `EmitGetAttribute`, `OpInterpolateAtCentroid` só se aplica a entrada **genérica** (varying do usuário). Leitura
     centroid de entrada builtin (`PositionX..W` no fragmento, `PointSpriteS/T`) emite `OpLoad`, como a leitura `Default`.
     A capacidade `InterpolationFunction` só entra quando alguma função de interpolação é de fato emitida.
  2. **Aproximação declarada, não silenciosa (`AGENTS.md` 5.1):** o valor lido é o do centro do fragmento, não o do
     centroid. Só difere com rasterização multisample, em fragmento parcialmente coberto. `EmitContext` ganha um contador
     das leituras centroid de builtin baixadas para `OpLoad`; `EmitSPIRV` (`emit_spirv.cpp`), depois de montar o módulo,
     soma num total do processo os módulos com contador não zero e emite `LOG_WARNING(Shader_SPIRV, ...)` nos 8 primeiros
     e depois um a cada 256, com o total e o estágio. O log fica em `EmitSPIRV` e não em `EmitGetAttribute` porque o
     `native-interpolation-harness` compila `emit_spirv_context_get_set.cpp` sem o logger.
  3. Nada muda no IR, no frontend, no lowering nem nos backends GLSL e GLASM (continuam recusando).
- **Dono, thread e lifetime:** o contador do `EmitContext` vive com o contexto (uma tradução); o total do processo é um
  `std::atomic<u64>` de leitura só para o log, incrementado pelas threads que traduzem (os workers da carga e a de
  compilação). Nenhum outro estado.
- **Não muda:** leitura centroid de genérico (ponteiro de componente com `OpInterpolateAtCentroid`: rodou no braço P sem
  queda); leituras `Default`; a recusa de `RescalingPass` para posição centroid por shuffle (S10-B1); a interface entre
  estágios; a chave e a versão do cache de pipelines (o SPIR-V é regerado a cada carga a partir do programa do jogo).
- **Testes (`tools/native-interpolation-harness`, caso "Native centroid SPIRV preserves generic and reciprocal W locations
  and flat inputs" de `native_interpolation.cpp`, ampliado, sem caso novo):**
  - centroid e não flat: exatamente um `InterpolateAtCentroid`, sobre o genérico; centroid e flat: nenhum, e a capacidade
    `InterpolationFunction` ausente;
  - em nenhuma combinação o interpolante de um `InterpolateAt*` chega, pelas cadeias de acesso, a uma variável decorada
    `BuiltIn` (conferido pelas decorações do módulo, não pelo id do contexto);
  - a leitura de `PositionW` existe como `OpLoad` de uma cadeia em `input_position` nas quatro combinações;
  - o contador do contexto vale 1 com centroid e 0 sem;
  - `PointSpriteS` centroid, se o contexto do harness definir `point_coord` sem alcançar código não ligado; senão a
    lacuna vai no relato.
  - **Mutações (cada uma derruba o caso por asserção; controle 0):** devolver a função de interpolação para a posição;
    não incrementar o contador; declarar a capacidade sempre que a flag for centroid.
  - Os quatro módulos continuam passando no `spirv-val --target-env vulkan1.0` quando `SPIRV_VAL` estiver definido.
- **Medidas e validação:** harness acima e `msvc-check`. Windows: `tests.exe "[native-interpolation]"`; Ocarina com o cache
  de pipelines em disco passa da carga em duas partidas seguidas (a segunda com o cache feito), chega ao título e à cena
  3D, e o log traz a linha da aproximação com o total; FE, Bananza e Pokopia abrindo (o tradutor é comum). Sem A/B: sai uma
  instrução de shaders de fragmento, fora do caminho quente da CPU; entra na próxima medição que já for acontecer.
- **Riscos declarados:** (a) valor de posição no centro em vez do centroid sob MSAA (hipótese de efeito: nenhum visível;
  o que derrubaria: borda de geometria diferente só em alvo multisample); (b) `OpInterpolateAtCentroid` sobre componente
  de genérico segue como está, aceito pelo `spirv-val` e pelo driver 610.88 da NVIDIA no braço P; outros drivers não foram
  testados; (c) o travamento depois do save (O0.18.3) é outro defeito e continua (candidato: 7.5-B2).
- **Pare se:** o conserto pedir mudança na interface entre estágios, no IR ou em outro arquivo de produção além de
  `emit_spirv_context_get_set.cpp`, `spirv_emit_context.h` e `emit_spirv.cpp`.

<!-- moved from docs/ocarina-plan.md (unlabelled sections, cleanup of 2026-11-23) -->

## Evidência em uso: causa da metade preta (O0.13.9 a O0.13.11)

### Parecer do delta S7-B1 de O0.13.11 (revisor, 2026-11-09; `8afad4f`)

**Aprovada a retirada da evidência, sem [B] novo nesse delta.** O texto invalida
explicitamente tanto 128/128 quanto a conferência de ponteiros; conserva a causa da
faixa somente pela evidência independente e impede reutilizar a sonda antes do reparo.
Isso resolve o grau do relato, não corrige nem aprova s7_probe.cpp: destino, cardinalidade
e sensibilidade continuam requisitos para voltar a usá-lo. Só leitura, sem repetir
sonda/dumps/testes. Nenhuma nova prova de tradução correta foi produzida.
