# Handoff do codador

Estado atual e ponteiros. O histórico (desenhos das entregas, notas de revisão) está em `docs/history/coder-2026-11.md`,
do T1 ao T3 em `docs/history/coder-t1-t3.md` e as mutações por item em `docs/history/coder-*-mutants.md`; consulte só quando o prompt pedir.

## 0. Cabeçalho

- Papel: codador. Atualizado em 2026-11-09; S10-B1/S11/S10-B2/S10-B3 sobre `d2346cc`, branch `dev`; `tempo` intocado.

## 1. Estado

- **Entrega atual:** na ordem pedida, **`91e8ebc` B1**, **`0456721` S11**, **`1f9c7fe` B2**, **`c626385` B3**.
  Relatos `native-shader-gaps.md` **S10.5/S11.1**; detalhe `history/coder-s11-deltas-validation.md`; uma linha no
  validation-log. Default compartilhado por duas SHFL preservado; HMMA compacto geral com inline sob guarda;
  TEX usa R20/R21 na disposição capturada e mantém escalar 2+2; H_AND correto antes do acumulador, tabela independente.
- **Medido:** 22/22 mutações finais por asserção; oito módulos SPIR-V validados; fixture 372 HMMA **8.325.652→57.936 B**.
  Comparação por caso não muda nenhum estado antigo; seis SIGSEGV do harness parcial e seis hidden sem fixtures
  continuam fora dos verdes. Corpus 85 mantém 79 aceitos; sem prova de imagem/cura do crash/custo na GPU.
- **Parada/próximo:** revisão só dos três deltas e S11, e um lote Windows (build MSVC/tests.exe, Ocarina abertura,
  título e Kokiri Forest, FE/Bananza/Pokopia abrindo); roteiros/limites em S10.5/S11.1. Sem buffer cache/tempo alterados.
  SPIR-V 1.3 com Workgroup na interface e anchor gather desatualizado foram relatados fora do recorte; não corrigidos.

- **Entrega anterior (codador A): S10.2 + S10-B1**, base `3151150`, 16 commits (`0370b8c` … `d4f5de3`, S10-B1 `0c3b65f`): corpus de 85 programas,
  **22 → 79 aceitos** (Eglantine e Lichii: 68). Sobraram dois motivos fora do tradutor: ISBERD de task/mesh (1 programa) e o cancelamento
  de barreira (5; prova de reconvergência vs no-op das referências). Relato **S10.3** em `native-shader-gaps.md`, evidência em
  `history/coder-s10-2-validation.md`, uma linha no validation-log. `ir_suite.sh` caso a caso contra a base: 312 → 344 casos, nenhum da base
  mudou. Mutações por asserção. S10-B1: escala de resolução preserva o centroid, shuffle + centroid recusa com exceção explícita.
- **Próximo passo:** revisão (localizada por família) e **um lote Windows**: build MSVC, `tests.exe "[native-shader]"`, Ocarina em Kokiri Forest
  com a contagem de recusas por motivo, FE/Bananza/Pokopia abrindo, pipelines centroid no Vulkan. Nenhuma cena foi vista; aceitar ≠ traduzir certo.
  Pontos para o revisor: o TEX geral só vale com offsets ou 3D LL (restrito de propósito); uma asserção do gather mudou (declarado);
  S10-B1 ficou como último commit por conflito de arquivo de teste, não por dependência.

- **Entrega anterior: delta 7.9-C1/C2**, conforme `gpu-contract-inventory.md` **7.9.5**, sobre `4222af7`:
  implementação/harness `398ccca`; relato **7.9.6**. Limite nativo desconta a página de cache nos dois lados;
  criação/união validam u64 antes do u32 e recusam união irrepresentável, sem deixar buffers Picked.
  Contadores distinguem binding, pedidos pós-filtro de download, cópia no PopAsyncBuffers e dispatch nativo registrado.
- **Próximo passo:** revisão independente só desse delta e do que toca; Windows/build completo e gates/A-B de 7.9.2,
  conforme 7.9.6. Nuvem: harness extraindo métodos reais com sinks falsos, O2 e ASan+UBSan 5/131 off e 5/130 on
  × três sementes por build (12 execuções); regressão storage-ranges 4/103; 20/20 mutações por asserção,
  controles 0/5 e executor 10/10 por grupo. Limites no relato.
  Header completo do cache e reporter passam em análise sintática; templates reais dos runtimes/link/MSVC/GPU/jogo não
  validados. Vulkan/OpenGL completos pararam nos cabeçalhos ausentes. Sem mudança no tradutor nem reabertura do restante
  do 7.9.2. A próxima dupla do S10 continua aguardando a rodada do usuário e seu pedido.

- **Entrega anterior: S6 + S10 famílias 1/2**, base `f313866`: S6 `bffb524` já existia e foi reconferido;
  IPA `6b10273`, SGXT/0x81a `2984bc2`, relato `fc0613f`. Medido no novo `dump ocarina.zip`: **4 → 4 → 22/85**
  aceitos (referência 68/85), sem regressão nos casos antigos; os mesmos cinco SIGSEGV do harness parcial não contam
  como verdes. Mutações novas/reexecutadas **1 + 11 + 7**, todas por asserção. Evidência e limites em
  `native-shader-gaps.md` **S10.1** e `history/coder-s10-validation.md`; uma linha própria no validation-log.
- **Parada pedida:** não continuar para 0xb07, handle uniforme ou swizzled add antes da rodada do usuário. Não houve
  mudança no buffer cache/limite 8 MiB/7.9. Fechamento remoto do 7.9 preservado no rebase.
- **Próximo passo:** revisão do diff e Windows: build MSVC, `tests.exe "[native-shader]"`, Ocarina/Kokiri Forest
  (imagem e contagem de recusas por motivo; pipelines centroid no Vulkan), FE/Bananza/Pokopia abrindo. Roteiro em S10.1.
  Sem GPU/jogo/A-B na nuvem; GLSL builtins centroid e GLASM recusam explicitamente. Nenhuma cura da cena 3D alegada.

- **Entregas de 2026-11-09 (base `6e28cc6`):** O1h (`94c92ed`, `96185b7`, relato `3ed27f9`: `EDEN_NATIVE_SKIP_HASH` e os três hashes, `ocarina-plan.md` O1h.1) e S6 (`bffb524`, relato `native-shader-gaps.md` S6.1). Pendentes: Windows (cinco rodadas do O1h; `tests.exe "[native-shader]"`), revisão do S6. S7: ver `native-shader-gaps.md` S7.1 (`tools/native-s7-probe`).
- **Entrega anterior: os dois [B] do parecer (base `0021fce`):** S9-B1 `b1a32f1` (recusa de faixa multi-registrador que cruza quartet acima da reserva) e
  O1g-B1 `8a46981` (macro de teste só com `ffmpeg-ci-av1`). Relato, mutações e limites em `native-shader-gaps.md` **S9.2**. Pendente: delta ao revisor;
  Windows `tests.exe "[native-shader]" "[native-av1]"` e um configure com FFmpeg de sistema. Famílias 1–3 do S9 não foram reabertas.
- **Entrega atual: S9 (pacote do PR #87 do Fritchii), famílias 1 a 3**, base `fea7d5a`: `9b00ca8` (ISETP.EX), `852f0f9` (F2I negado), `7c0f97d`
  (sombra FADD/FMUL/FFMA/ALD), ajustes `3195874`/`37381db`. Aceitos no dump de 135: 0 → 1; sem regressão no `ir_suite` caso a caso.
  Relato, o que ficou de fora e por quê (inclui o ajuste de buffer cache, lido e não portado) em `native-shader-gaps.md` **S9.1**.
  Pendente: revisão (localizada por família), Windows `tests.exe "[native-shader]"` e jogos. Não toquei no `tempo`.
- **S7 (vídeo do Ocarina), investigação aberta, sem causa:** os três programas estão no `dump_ocarina.zip` (bases `296cabd700`/`296cac2f00`/`296cadda00`) e hoje traduzem
  inteiros. Comparei 206 formas sem uniforme/warp contra o Eglantine por execução: coincidem (os 5 desvios do `0x291` são artefato dos espelhos de uniforme).
  Não comparei HMMA (139 palavras, o Eglantine recusa) nem LDSM (61; leitura confere a semântica). Pista não executada: HMMA real com destino sobreposto a A
  (`D=R4`, `A=R4..7`, B=R154). Os scripts ficaram na pasta de rascunho da sessão, não no repositório.
- **Investigação Ocarina (S7): bloqueada, nada alterado.** O zip `dump_zelda_ocarina` não contém os programas `…bd700`,
  `…c2f00`, `…dda00` (só 135 recusados de outro build, nenhum com `0x4a4` nos offsets antigos); detalhe e opções em
  `native-shader-gaps.md` **S7**. Planejador/usuário: enviar o dump de `7c6b6b5`/`9657d6d` ou decidir uma chave para gravar
  programas traduzidos. Os quatro deltas dos bloqueantes já estavam entregues (abaixo); nada novo neles.
- **Entrega atual: quatro deltas, na ordem pedida, aguardando revisão independente de cada delta**
  (`history/review-queue-2026-11-08.md` 3/B2, 2/B1, 1/B1 e 1/B2). Estes registros prevalecem sobre os relatos anteriores
  dos mesmos itens conservados abaixo; nenhum bloqueante foi autoaprovado pelo codador.
  - **S5 B2:** teste/mutações `ce076b7`, relato `d951724`, `native-shader-gaps.md` **S5.2**. O curto-circuito realmente
    exige retry, mas não foi encontrada tradução final errada: a passada parcial é limpa e o wrapper reconstrói com a
    reserva correta; teste de valor 26, fontes UR16/UR32/UR48, fronteira e sombras/spills. Sem alteração de produção.
    Reserva 3/1062, adjacente 53/19830, puro 3/61; 2/2 mutações, controle 0/19, executor 10/10. Retirada a generalização
    da sonda de S5.1. O0.11 já registra que o braço sem a reserva também tem a metade preta.
  - **S3 B1:** correção/teste `f9c8d98`, relato `337eca9`, `native-shader-gaps.md` **S3.2**. Ambas as metades de
    UR62:UR63 são mapeadas: high da fonte zero, high do destino descartada sem tocar R183; alias e spills no IR.
    Wide uniforme 4/3325, adjacente 54/20216, vetorial wide/high 6/549064, puro 3/61; 2/2 mutações, controle 0/20,
    executor 10/10. Antes, a=0/UR62=0/R183=deadbeef produzia deadbeef00000000 em vez de zero.
  - **O1c B1:** código/harness `120cd5f`, relato `0f074c7`, `ocarina-plan.md` **O1c.2**. Filho IPC retém a sessão pai
    para manter o timer após fechar o handle pai; lista não retém objetos IPC filhos, sem ciclo. Último filho solta o
    pai depois de liberar o mutex. Header completo de produção com fakes; pai fechado com filho aberto/criado,
    attach posterior, eventos, dreno, último de dois filhos e teardown/segunda emulação. Ring 13/56 ×6, lifecycle
    2/106 ×6 (O2/ASan+UBSan); 3/3 mutações nos dois casos, controle 0/2, executor 10/10.
  - **O1c B2:** código/testes `6f6c25b`, relato `e7d3710`, `ocarina-plan.md` **O1c.3**, detalhes dos casos em
    `history/coder-o1c-b2-mutants.md`. Runner usa header_mutants/catch2_executor comuns, sem os alterar. Os 20 originais
    foram reexecutados; ensaios de mono/não finitos/clear foram tornados definidos e a rodada final repetida: 20/20,
    21 combinações por asserção, controle 0/13, executor 10/10. Compilação/enumeração vazia-falha/mutação inválida
    recusadas. Harness final ring 13/56 ×6 + lifecycle 2/106 ×6, tudo passa; detect_leaks=0, sem medir vazamento.
- **Pendente Windows:** build MSVC (`nx2_audio_services.h` com tipos reais e `audio.cpp` não compilados no emulador na
  nuvem), `tests.exe "[native-shader]"` e `"[nx2-audio]"`; gates de Ocarina/FE/Bananza/Pokopia anteriores preservados
  conforme os docs dos itens. Fakes não validam IPC/kernel/sink host nem timer concorrente ou ShutdownMainProcess real.
  Sem jogo/A-B na nuvem; nenhuma cura da metade preta alegada. Linhas append-only dos quatro itens no validation-log.


- **CORREÇÃO do S5 (O0.7):** o `0x4a4` estava mapeado para o `0x824` por erro meu (imediato como multiplicador); o certo é `0x424`
  (imediato no somando), como a referência. Corrigido com teste de fórmula certa e mutação que o distingue do `0x824`; o
  relato do S5.1 que acusava a referência foi retirado. Reserva do banco (`17f8e3f`) não foi alterada.
- **Última entrega (S5):** base `85d624a`. `1ea4676` `0x4a4` (UIMAD imediato) → `0x824` (a referência manda para `0x424`,
  que aqui dá resultado errado); `17f8e3f` fronteira da reserva do banco uniforme estendido = menor registrador que um
  uniforme nomeado mapeia (era R168 fixo), com nova passada se a marcação por opcode deixar um uso passar. **Adaptação
  própria, não porte em bloco** (o layout de uniformes do Eglantine difere e os testes daqui fixam o nosso). Detalhes,
  o que não foi importado e o que o Windows precisa mostrar em `native-shader-gaps.md` **S5.1**; linha no validation-log.
  - Nuvem: `ir_suite.sh` inteiro 297 casos um a um idênticos ao baseline + 4 novos; 14 mutações derrubadas, controle 0/18.
  - **Atenção:** a palavra `98ce7810` é `IADD3 R206 = R152 + 0x20` (destino R206, não R152) e só deixa de ser rejeitada se o
    shader do Ocarina não nomear UR22 ou menor; não tenho o shader. Mudei um teste existente (gather, R168→R182) por ser
    o que fixava a fronteira antiga; está dito em S5.1.
  - **Pendente:** revisão (localizada); Windows (S5.1, última seção).
- Antes: S3/S4 (`f58d273`/`4b3aba0`).

- **Última entrega (S3, S4):** base `fec2741`. **S3** `f58d273`: `0x8a5` → `0x825` no lowering uniforme, guarda recusado
  com mensagem, 3 casos/2939 asserções, 10/10 mutações (3 novas), regressões do `ir_suite` limpas. **S4** `4b3aba0`:
  **hipótese não confirmada**: a rejeição já é memoizada em `ShaderCache::ThrowIfRejected`; só acrescentei contadores
  nos caminhos lentos. Notas e leitura com `arquivo:linha` em `native-shader-gaps.md` S3.1 e S4.1; duas linhas no
  validation-log.
  - **Pendente:** revisão dos diffs (localizada); Windows: build, `tests.exe "[native-shader]"`, Ocarina (7 shaders sem
    `unsupported native opcode`; se persistir congelada, ler as linhas `Native shader rejection ...`), FE e Bananza abrindo.
  - **Sugestão ao planejador:** S4 pode ser encerrado como "já atendido" se o log mostrar `remembered` ~7; o custo
    restante por dispatch rejeitado (FlushWork/FlushCaching antes do pipeline) seria outro item, só com medida.

- **Última entrega (O1c): `auddmg:u` e `audsmx:u` do Switch 2**, adaptação própria (sem port integral) da referência
  Eglantine `78743f3`, sobre `8ea9f61`: `3798531` (parte pura `nx2_sysmix_ring.h`, teste, `tools/nx2-audio-harness`) e
  `d4798f2` (serviços, registro em `audio.cpp`, CMake; remove o serviço vazio de `dca637e`). Notas, suposições e pontos
  de contrato em `ocarina-plan.md` **O1c.1**; linha no validation-log. Nuvem: harness O2/ASan+UBSan, 13 casos/56
  asserções por rodada, 20/20 mutantes. `aud:u` e kernel intocados.
  - **Pendente:** build Windows (`nx2_audio_services.h` e `audio.cpp` não compilam na nuvem), `tests.exe "[nx2-audio]"`,
    Ocarina com o log de `Service_Audio`, FE e Bananza abrindo. Revisão do diff (classe contrato).
  - **Sugestão ao planejador:** acrescentar `tools/nx2-audio-harness/run.sh` e `mutants.sh` à tabela da seção 6 do AGENTS.
    Não editei o AGENTS.
  - `dev` avançado de `15d5608` (local, era ancestral) para `8ea9f61` com `--ff-only` antes da entrega.

- **7.5 interrompido por lacuna de lifetime/escopo**, relato `2c2472b` em `gpu-contract-inventory.md` 7.5.8;
  linha acrescentada no validation-log. **Nenhum código do 7.5 entregue.** Rascunho não compilado/testado foi
  retirado da árvore e preservado só em `/workspace/work/7.5-exploration`, fora do repositório.
  - `query_cache.h:313-317` Free + retorno antes do cache para IsAFence relaxado; o streamer já guardou o ID
    para sync/Pop (`vk_query_cache.cpp:367-368`), e ReleaseQuery permite reuso (`query_stream.h:126-141`).
  - Falta fechar identidade/aposentadoria e invalidação/reescrita dos reports cedo sem mudar silenciosamente a
    concessão de 7.5.5/7.5.7. O relato traz cadeia e contraexemplo deduzido, não reproduzido.
  - Próximo passo do planejador: fechar esse ciclo; delta ao revisor se introduzir mecanismo/dono/lifetime novo.
    Só então retomar a extração compartilhada, integração e casos/mutantes de 7.5.3.
  - Zero casos/mutantes/sintaxe Vulkan do 7.5. K1 e o delta A3/A4 abaixo permanecem disponíveis para Windows.


- **Última entrega de código: delta B1/B2 de A3/A4**, após o K1, base `6c0af7f`.
  Produção `b1b304d`; testes/harness `83b4aad`; relato em `gpu-produced-data-plan.md` 13.19 e validation-log.
  - B1: corpos reais de acumulação/execução Maxwell/Kepler + interpretador real; macro termina em lote,
    parâmetros atravessam entradas e span muda entre classificação e consumo. Hardware/JIT não cobertos.
  - B2: Ready vencido vira Timeout sob o mutex terminal; caso em linha expira em Read, sem waiter.
  - Harness O2/TSan/ASan+UBSan, lex/sementes 11/12: 19/237 + 12/98 em cada rodada. Mutantes 35/35,
    52 combinações por CHECK/REQUIRE, baseline 0/31 e controles 10/10. Vazamento não validado.
  - Pendente: revisão independente do delta; build MSVC, `tests.exe "[cmd-diag]"` e gates reais anteriores de A3/A4.
- O 7.5 autorizado foi iniciado e interrompido pelo contrato acima; base de código preservada `ddd4713`.


- **Entrega K1** sobre `0e1980b`: produção `a140e7d`, testes `029ca23`, relato `772f58a` em
  `ocarina-plan.md` O1.3 e linha acrescentada no validation-log. Pronto para build, sem alegar validação Windows.
  - ABI Atmosphère confirmado: tipo 3 e s64 nos dois ABIs, ilp32 valor R2/R3 e timeout R4/R5.
  - Nuvem: 6 rodadas (O2/ASan+UBSan, sementes 1/11/12), cada uma 5 casos/44 + 2 wrappers/20;
    8/8 mutantes por asserção; controles comuns 10/10 por runner. Vazamento não validado (detect_leaks=0).
  - Ajuste do fixture `e99ae16` (relato `4b0d4f9`): referência explícita do KThread até join; só teste.
  - Windows: compilar kernel e `tests.exe "[k1],[k1-wrapper],[k1-kernel]"`; o caso de kernel/scheduler
    não foi compilado/executado nem mutado aqui. Ocarina com log e estatística; boot FE e Bananza.
  - Gerador SVC continua fora de sincronia, somente assinatura e trechos correspondentes editados à mão.
- **Em seguida, autorizado nesta sessão:** dois [B] de A3/A4, delta `gpu-produced-data-plan.md` 13.18,
  relato 13.19; depois 7.5 por `gpu-contract-inventory.md` 7.5.7/7.5.3/7.5.5, relato 7.5.8.


- **A3/A4 implementado: `0bd820e`**, pelo fechamento de `gpu-produced-data-plan.md`
  13.1–13.10 + prevalências 13.13/13.15. Relato, evidências, custos, mutações e limites em **13.16**.
  Token explícito `EDEN_LIST_DIAG=cmd`; referência histórica privada, fonte executada intacta.
  Reset de 7.5 e K1 não alterados; 4.2 não liberada.
- **Verificado na nuvem:** receita compartilhada 18 casos/228 asserções; integração real de pusher,
  funções do puller e ring com colaboradores falsos 10/74; O2, TSan, ASan+UBSan, ordem fixa e seeds
  11/12. 29 mutantes distintos derrubados por asserção, executor 10/10. Regressão ListDiag 135 casos
  (132 passam, 3 falhas esperadas), três builds/dois grãos; modelo anterior 29 cenários, rodada curta.
  LSan indisponível sob ptrace: detect_leaks=0, declarado. Unidades reais conferidas por sintaxe,
  não ligadas num emulador; nenhum MSVC/Vulkan real/jogo/A/B. Detalhe exato em 13.16.
- **Próximo passo:** revisão do diff; Windows conforme 13.16: build, tests.exe [cmd-diag], Bananza
  com command list comprovada, lifecycle/split 0/1/2 e logs de cobertura/interferência. FE mede custo
  desligado na próxima rodada conjunta. Limites dos fakes e dos ramos sem execução real não são aceite.
- **Rotas:** somente NI direto à cópia do ring é observado. FrontCallMultiMethod e puller NI:
  front-consumed; sem split: no-split. Nenhuma rota adicional encontrada; unclassified continua
  indisponível, nunca igualdade. A parada anterior de 13.14 foi resolvida por 13.15 e está superada.
- **Lifetime:** cancelamento CPU não libera cópia GPU pendente. Após tick, a fonte removida volta ao
  anel normal de aposentadoria para preservar consumidores posteriores. Sem dono, Composite revoga
  as observações da sessão. Recuperação completa de falhas parciais Vulkan não foi demonstrada.

- **Em paralelo: investigação 7.5 anterior ao fechamento**, `d5fa82f`, base investigada `f4672da`;
  antes de publicar, preservado o avanço remoto até `7f0ea51` por rebase dos dois commits locais. **Só documentação, classe contrato; não é desenho fechado.**
  `gpu-contract-inventory.md` **7.5.3** responde Q1–Q4/B1/B2 com arquivo:linha, fronteiras,
  transições/consumidores e graus de evidência; propõe segmentos/checkpoints por época com cap e
  contrapressão, alternativas/custos e extração pura usada pela produção.
  - **Verificado por leitura:** multibanco não garante ordem física; cauda e carry CPU/GPU divergem
    na troca isolada por pausa; caminho especial não faz resolução GPU normal. Sondas aritméticas
    temporárias confirmam offset reciclado fora da faixa copiada e defeito de índices de N em 2048.
    Não são execução Vulkan nem teste de produção. `git diff --check` limpo; linha append-only no
    `history/validation-log.md`. Nenhum harness, mutação, sanitizer, MSVC, shader, jogo ou A/B rodado.
  - **Próximo passo: planejador** confere 7.5.3, escolhe mecanismo/caps/esperas e alcance dos drivers
    e fences, e fecha o desenho; delta ao revisor pelos gatilhos de AGENTS 2 antes de implementar.
    B1/B2 não declarados encerrados. Viabilidade da extração é proposta, sem diff implementado.
  - **Limites:** nenhum fonte/teste/ferramenta alterado; não implementada a troca de reset;
    A3/A4 preservados e seguem no estado abaixo. Sem validação de Qualcomm/ARM/Turnip; Vulkan só
    lido. Teste puro compartilhado, validação real de valores/lifetime e A/B ficam para execução
    após fechamento. Não codar pelo rascunho 7.5.1 nem pela proposta 7.5.3.


- **Antes: T1-B1 e G3**, sobre `21c1f7b`; relato em `test-suite-health.md` T1.5.
  - **T1-B1** `cae1b51`: `ir_suite.sh` com Makefile e `-MMD`, falha em compilação quebrada, `ir_mutants.py` constrói antes;
    os dois cenários da sonda recusados/tratados.
  - **G3** `99cfb8e` `b194d47`: `native_qmd.h` sem poda, descritor fora do estado, limite 2^18 com `"QMD history
    limit"`; `kepler_compute.cpp` loga com limite de taxa. Todas as transições idênticas (800 000 chamadas, 0 diferenças).
    `sizeof(State)` 12 B, 59 B/entrada medidos. `native_semaphore.cpp` 12 casos/8865; mutantes 4/4.
  - **Não compila na nuvem:** `kepler_compute.cpp`. **Pendente:** revisão do delta; `tests.exe "~[.]"`; A/B FE contra
    `21c1f7b` (sem "QMD history limit" no log); `tests.exe "[udp-local]"` (G4, anterior).
- **Antes dela: B2 do 7.7 e descritor imutável (7.7)** (`37ef65a`..`3d11fe6`, 7.7.6), aguardando B1.

- **Antes dela: lote 3** (base `8d951bd`): `a625ee8` (7.7, agora substituída pelo acima) e `6394ceb` (A2.1,
  `Work outcomes`, inalterada). Verificação e mutações em `docs/history/coder-lot3-validation.md`.

- **Entrega anterior: correção do executor de mutações R2**, sobre `94eef89` (revisão 5.18):
  `7fc2d7f` calibra o retorno normal do Catch2 com controles de uma e duas asserções e valida
  o XML antes de contar uma derrubada. Aceita o protocolo observado (42 fixo ou contagem),
  mantendo a recusa de condição fatal, exceção, seleção vazia e falha de ferramenta.
  Sem mudança de produção ou do teste D1.
  - Catch2 **3.7.1**, GCC 14.2.0: protocolo observado **42/42**; **10/10 controles reais**
    classificados, incluindo CHECK, REQUIRE e dois CHECKs falsos. Controles sintéticos também
    exercitaram os dois protocolos e recusaram status fatal Windows com XML de asserção.
  - `mutants.sh`: controle sem mutação **0/40**; **35/35 mutações** aplicadas, compiladas e
    derrubadas, cada uma com **40 casos isolados** (1400 execuções); **182 derrubadas**.
    Listas e contagens idênticas a `docs/history/coder-l4-mutants.md`.
  - Pendente: revisão deste delta; validação MSVC e as medições indicadas em 5.18.

- **Entrega anterior: R1/R2 da revisão 5.16.4**, sobre `89e974c` (`l4-policy-design.md` 5.15.3 e 5.16.4);
  só teste, executor e docs, sem produção. A onda 1 de L4 (5.14/5.15) já está no `dev`.
  - R1: o D1 usa `REQUIRE` na cardinalidade de `problems` antes de indexar. R2: `mutants.py` só conta
    falha normal de asserção (relatório XML do Catch2); sinal, exceção, seleção vazia e falha de ferramenta
    saem com código 2. Controles em `tools/common/catch2_executor_controls.cpp`
    (`mutants.sh --controls`): 9/9, inclusive SIGSEGV sem `CHECK`/`REQUIRE` recusado.
  - Verificado: `run.sh` 6 execuções puras de **38 casos / 304 asserções**, 15 processos reais (15
    asserções cada), captura D2 16; **35 mutações**, 182 derrubadas, todas por falha normal; listas
    idênticas a `history/coder-l4-mutants.md`; controle 0/40.
  - **Pendente (inalterado):** revisão do delta; compilação MSVC de `core/core.cpp`, `video_core/gpu.cpp` e
    `video_core/back_thread_stats.cpp`; alvo `tests` (`YUZU_TESTS=ON`); perfis de 5.10, log real e `.info`;
    A/B FE (pai `12c3db1` / novo); copiar o `vibeden.ps1` novo para `E:\GitRepos\vibeden-tools`.
  - **Contrato vigente de D1/D2 e fora do recorte:** como em 5.15.1 (D1 rejeita qualquer alias merge
    diferente de `0`/`1`; D2 congela grão e junção no primeiro acesso; `requires` vazio em produção).
- **Antes dela:** T4.3 implementado e validado; plano do T4 11.6/11.7 e
  `docs/history/coder-t43-mutants.md`. Nada desse marco foi alterado nesta entrega.

## 2. Como trabalhar

- Para continuar esta entrega: `AGENTS.md`, este handoff e `native-shader-gaps.md` **S10.5/S11.1**;
  aguardar revisão/rodada Windows antes de atribuir a cura da queda ou abrir outro item.

- Para o delta 7.9 anterior: `AGENTS.md`, este handoff e `gpu-contract-inventory.md` **7.9.5/7.9.6**.
- Para o S10 anterior: `AGENTS.md`, este handoff, `native-shader-gaps.md` **S10/S10.1** e
  `history/coder-s10-validation.md`; aguardar o log/imagem do Windows antes da próxima dupla de famílias.
- A rota NI anterior continua aguardando fechamento atualizado de `gpu-produced-data-plan.md` 13.14;
  não implementar 13.1–13.10/13.13 pelo rascunho.

- `AGENTS.md` 2 define a classe da mudança e o fluxo. Comece com `git fetch origin dev`, traga o commit do prompt e faça
  push no `dev`.
- Faça só o que o prompt pede e pare no fim, com os hashes.
- Quando o prompt pedir só o desenho, não escreva código.
- Commits pequenos e independentes, um por assunto.

## 3. O que a entrega traz

- Os hashes.
- Os harnesses que cobrem a mudança (`AGENTS.md` 6), com a contagem de casos de cada execução.
- Cada mutação feita: o caso que a derrubou, ou que nenhum derrubou. Mutação que não compilou não conta; refaça.
- O que não compilou na nuvem, por arquivo.
- O que só o build do usuário confirma.

## 4. Armadilhas

- Rode os harnesses como `sh tools/.../run.sh`; desde `d2026cf` eles param na primeira falha.
- Um harness que reaproveita o binário de uma build que falhou dá resultado falso: apague o binário antes.
- Mensagens de log emitidas antes de `Log::Initialize` se perdem (o `System` é construído antes, nos dois frontends).
- O clone pode vir raso: `git fetch --unshallow origin dev` antes de procurar um SHA.
- Um `[!shouldfail]` documenta um defeito conhecido: não o apague. O harness de uploads não tem nenhum desde o T4.3. `mutants.sh` roda cada caso sozinho (vírgula no nome precisa de `\\,` no Catch2); o `echo` do dash expande `\n`, use `printf`.
- Teste de um grão específico fixa o grão; os demais usam `TestGrain()`.


## 5. O1g — entrega do segundo codador (2026-11-08)

- Contrato O1g.0 `97608db` + `718a07e`, contexto O0.12; referência Eglantine `78743f3` em clone esparso de rascunho.
- Pacote `5849f24`; backend/integração/chave `1f9ee8c`; testes `c364262`; relato `e427a8b`.
  Detalhes em `ocarina-plan.md` **O1g.1** e `history/coder-o1g-validation.md`; acrescentada só a linha desta entrega
  no validation-log. `git pull --rebase origin dev` antes do push preserva o trabalho paralelo de shaders.
- `EDEN_NX2_AV1_DECODER=gav1|ffmpeg`, temporária, padrão gav1; falha de abertura/disponibilidade/hardware faz fallback
  logado; falha posterior segue decode_error, sem trocar referências no meio do vídeo. Adaptador para os três planos
  existentes; conversor, threads donas, MaximumDecodedAhead, aud:u e código H264/VP9/VIC intocados.
- Objetos GCC reais do serviço, novo backend e wrapper FFmpeg; backend ligado ao pacote real. Harness O2/ASan+UBSan
  6 casos/227 asserções ×6; 8/8 mutações por asserção, controle 0/6 e executor 10/10 por grupo (3 grupos); sonda de
  decoder VIC ausente também derruba o caso de compatibilidade por REQUIRE. detect_leaks=0, sem medir vazamento.
- **Limitação do pacote fixado:** Linux enumera AV1 só libdav1d, sem hardware; archive Windows também não mostra
  decoder/hwaccel AV1 hardware. Pacotes e checksums baixaram, nenhum bloqueio de rede. H264/VP8/VP9 e hw configs
  confirmados no Linux; símbolos preservados no Windows. GPU solicitado deve cair visivelmente para gav1;
  não contar esse braço como AV1/GPU. Pacote hardware diferente exige outro pedido; confirmar log no MSVC.
- Pendente: build/link MSVC, tests.exe [native-av1], serviços/worker/teardown reais, Ocarina/Bananza, vídeo H264/VIC do
  FE; A/B de O1g.1 (gav1/Cpu, ffmpeg/Cpu, ffmpeg/Gpu, com verificação do backend efetivo). Sem emulador, GPU, jogo,
  A/B ou reconstrução de FFmpeg na nuvem. Sem alegar ganho nem cura da metade preta. Revisão do diff pendente.
