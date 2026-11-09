# Handoff do revisor

Estado atual e ponteiros. O registro de cada revisão (evidências, sondagens, contagens) está em
`docs/history/reviewer-2026-11.md`; o handoff anterior, completo, na seção 12 dele.

## 0. Cabeçalho

- Papel: revisor. Última rodada sobre `4b927a0`: deltas S10-B1/B2/B3, S11 contra desenho e G1.1.
  Parecer `59de435`; código de produção não alterado.

## 1. Estado

- **Pedido atual concluído sobre 4b927a0, parecer 59de435: nenhum [B] novo.** S10-B1/B2/B3
  encerrados nos deltas 91e8ebc/1f9c7fe/c626385, parecer S10.6. S11 0456721 aprovado por leitura
  contra hmma-design.md, parecer S11.2: helper único com K por argumento aceito; medição integral
  c2f00/dda00 e custo/runtime Windows continuam pendentes, sem aceite medido do padrão.
  G1.1 bc26ca3 aprovado por leitura em game-notes.md G1.3; pool mapper/Update reais não executados.
- **Verificação atual:** só leitura independente de produção/adjacente/desenho/testes/receitas/relatos,
  diff check. Nenhum teste redundante repetido, nenhuma execução nova de IR/SPIR-V/GPU ou sanitizers.
  Seis SIGSEGV e seis hidden sem fixture não são verdes. [D]: anchor gather-half-order-swapped
  ausente no runner completo; Workgroup na interface SPIR-V 1.3 é defeito preexistente para pedido
  próprio do planejador. Gates de imagens/cache/custo S11.1 preservados. O1h e S6 reconferido
  permanecem fila separada, sem parecer novo nesta rodada.
- **Estado anterior S10.4 substituído por S10.6:** os três bloqueantes daquela rodada estão encerrados;
  as evidências/parecer original continuam no plano e no histórico, sem reabrir o lote inteiro.
- **7.9-C1/C2 encerrados no delta `398ccca`**, sem [B] novo; inventário **7.9.7**. Validação larga de
  criação/união antes de estreitar, rollback de Picked e padding conferidos; queued após filtro, copied
  após interseção viva e dispatches nativos registrados no mesmo relatório. Inferência NVN preservada.
  A/B, memória, imagem e riscos dos pools/T4 continuam; não reabrir todo o 7.9 por rotina.
- **Verificação da rodada anterior:** leitura dos 16 commits de código, relato S10.3 e adjacente; fontes Mesa NAK
  fixadas em `06751eb48c6e9cd361721663f79886b4a5825a00` e Eglantine `78743f3`. O2 do lowering real
  confirma TEX LOD R19/offset R20 em vez de R20/R21 e aceite H_AND/AND/P1. Python booleana: 10/24
  divergências H_AND; trace da condição mostra a recusa da segunda SHFL Default. Cache helpers O2:
  oito fits perto de 4 GiB e duas recusas antigas. Não executou passe IR/GPU; sem corpus/harness
  completo/mutantes/sanitizers/pacotes/MSVC/Vulkan/GL/jogo/A-B. Contagens recebidas são relatos.
- **[D] da rodada anterior:** gather passa slots de offsets de 8 bits ao extrator comum de 6, domínio efetivo
  ainda sem prova; três anchors antigos de compare HSETP2 não existem no runner final, que falha
  fechado, não conta kill. Parada por escopo de task/mesh e reconvergência aceita sem portar no-op;
  não prova que toda correção futura de barreira precise sair do lowering. 79/85 não prova valor.
  O0.14 rodou 3151150, pré-S10.2: não atribuir a queda ao lote sem evidência. Gates Windows mantidos.

- **Rodada anterior sobre `25a5642`. Três [B] juntos**, parecer `f6130ee`:
  `native-shader-gaps.md` **S10.1.1**: S10-B1, escala de resolução recria PositionX/Y sem centroid e
  o marcador de shuffle sobrescreve a localização. `gpu-contract-inventory.md` **7.9.4**: 7.9-C1,
  descriptor perto de 4 GiB arredonda para 4 GiB no cache e wanted_size u32 vira zero; 7.9-C2,
  bytes baixados exigidos em 7.9.2 não são observados pelos contadores de tamanho de binding.
  **SGXT `2984bc2` aprovado por leitura**, sem [B]. IPA e cache voltam apenas nesses deltas e no que tocarem.
- **Verificação daquela rodada:** GCC 14.2/O2: dez formas IPA Default com lowering idêntico ao pai de `6b10273`,
  dez centroid aceitas, incluindo XY; helper/alinhamento reais reproduzem wanted_size=0 em leitura e
  escrita perto de 4 GiB, controle de 15,8 MiB íntegro. Python estrutural/aritmético, sem executar passe
  IR. Diffs/relatos/consumidores conferidos; sem repetir corpus/harness completo/mutantes/sanitizers,
  módulos/glslang, sem pacotes/MSVC/Vulkan/GL/jogo/A-B. Execuções recebidas não viram execuções próprias.
- **[D] anteriores:** fold de W compara só atributo, mas FMUL no_contraction e recusa de IPA.MUL nativa
  impedem o contraexemplo comum atual (suspeita retirada como bloqueante); resguardar ampliação futura.
  Consulta limitada de continuidade preserva bytes, mas pode contar recorte falso na fronteira exata;
  leitura do limite do dispositivo por chamada aceita. Dispatches podem usar WorkOutcomes existente,
  não o contador de chunks do worker; downloads continuam faltando. Driver centroid, build dos templates,
  A/B/memória e riscos dos pools/T4 continuam nos gates anteriores. A falta de revisão S10.2 e de
  downloads era o estado daquela rodada, superado pelo parecer atual acima.

- **Rodada anterior sobre `f313866` (7.9 fechado depois em 7.9.2). Três [B] juntos:**
  `gpu-contract-inventory.md` **7.9.1** (7.9-B1: limite sobre tamanho final alinhado, sem overflow;
  7.9-B2: recuo escrito com teto arbitrário viola alcance R1) e
  `history/review-queue-2026-11-08.md` **7** (S7-B1: matcher ignora endereço, cardinalidade e reutiliza matches).
  A espera por fechamento de 7.9 foi superada por 7.9.2; o diff tem o parecer atual 7.9.4 acima.
  Retorno só dos deltas nos gatilhos de AGENTS 2. Causa da faixa confirmada pelo experimento do usuário em O0.13.10 permanece;
  isso não valida globalmente o tradutor. Nenhuma alteração de produção.
- **S9-B1 e O1g-B1 encerrados por leitura** (`b1a32f1`, `8a46981`, relato `8ff7d15` S9.2).
  Substitui o estado pendente desses dois bloqueantes abaixo. Parecer na fila 7; gates Windows O1g mantidos.
  S7.1/`615b5cc` exige ajuste da evidência da sonda, sem reabrir a causa independente do binding.
- Verificação: leitura de desenho/diffs/relatos e adjacente; reprodução superficial Python do matcher
  aceita permutação e store extra. Sem dumps/execução IR/harnesses/mutantes/sanitizers/pacotes/MSVC/Vulkan/
  jogo/A-B nesta rodada. Contagens anteriores são relatos; diff check limpo. Linha append-only no validation-log.


- **Revisão dos três lotes sobre `9d03166`: dois [B] juntos na fila 6.**
  **Lote 1 aprovado:** `ce076b7`/`d951724` (S5 B2), `f9c8d98`/`337eca9` (S3 B1),
  `120cd5f`/`0f074c7` (O1c B1) e `6f6c25b`/`e7d3710` (O1c B2). Esses quatro bloqueantes
  estão encerrados por leitura; integração Windows anterior permanece. Sem nova bateria desses itens.
- **S9 famílias 1/2 aprovadas por leitura; família 3 ajustar [B] S9-B1.** ALD multicomponente pode
  atravessar quartets remapeados separadamente: reserva R200, ALD R207:R208 com vértice R196 vira
  ALD R195:R196, perde R208 e corrompe R196. Sonda dirigida GCC 14.2/O2 confirmou aceitação/emissão
  e efeito das cópias, com controle R244:R245 correto; pai de `7c0f97d` recusa ambos. Não é execução
  IR/GPU. Teste entregue não cobre essa borda. Exigir valor/preservação ou recusa explícita das faixas
  sem suporte, incluindo 3/4 componentes e sensibilidade ao erro. Formas antes aceitas não tiveram
  mudança identificada; combine=3 está nos negativos, outras recusas/limites descritos na fila.
- **O1g pacote/backend aprovados por leitura, testes ajustar [B] O1g-B1.** Padrão gav1/threads=4,
  fallback só na abertura, frames/stamps próprios e reset após quiesce/join conferidos. Testes globais
  exigem dav1d e hardware mesmo nos builds preservados sem essas capacidades; configure externo só
  habilita h264/vp8/vp9. Vincular garantias do teste ao pacote/configuração prometida, sem mascarar
  ausência indevida no Takoroka por skip. Pacote AV1/GPU não demonstrado; fallback não mede GPU.
  Pendem MSVC/link, testes, IPC/timer/sink, vídeos e A/B definido em O1g.1; padrão não muda.
- **Verificação desta rodada:** leitura de diffs/relatos e adjacente; única sonda por suspeita declarada
  de perda de continuidade ALD, dois builds O2 (atual/pai), sem alterações de produção. Sem repetir
  harnesses completos/mutantes/sanitizers/diferencial/pacotes, sem MSVC/Vulkan/jogo/A-B. Evidências
  recebidas não são reexecuções. Fila 6 e linha append-only no validation-log; diff check limpo.
  Retorno somente S9-B1/O1g-B1 e o que os deltas tocarem. 7.5.11 continua fila própria.

- **K1/O1: diff aprovado por leitura, sem [B].** Parecer `ocarina-plan.md` **O1.4**, fechamento **O1.2**,
  relato **O1.3**; commits `a140e7d`/`029ca23`/`e99ae16`. Conferidos transporte s64 nos dois ABIs, low s32
  legado, leitura validada, espera/fila e faixa sem volta. **[D]** kernel fixture ainda não compilado/executado;
  timeout positivo sozinho não prova enfileiramento. Pendem build/tests.exe e gates de boot de O1.3.
  K1 continua hipótese forte da causa do boot, não confirmação da SVC nem de renderização correta.
- **A3/A4: B1/B2 de 13.18 encerrados; delta aprovado por leitura, sem [B] novo.** Parecer
  `gpu-produced-data-plan.md` **13.20**, relato **13.19**, commits `b1b304d`/`83b4aad`.
  Corpos reais Maxwell/Kepler agora exercitam macro/continuação/span mutável; terminal recusa Ready vencido
  sob o mutex sem mudar retenção GPU. **[D]** limites de hardware/JIT/native_context/LSan, época do ledger,
  alcance das métricas e custo desligado continuam. Pendem build MSVC/Vulkan, tests.exe, A/B FE cmd desligado
  contra `489357f` e Bananza opt-in para cobertura/interferência. Não libera o conserto geral da 4.2.
- **7.5.9: ajustar antes de implementar; dois [B] juntos em `gpu-contract-inventory.md` 7.5.10.**
  **B1:** amostra adiada pode sobrescrever Payload final posterior no mesmo endereço, que publica cedo e
  retorna antes de marcar reescrita no mapa. **B2:** SyncOperation apenas enfileira; sem outra fence/coalescência,
  fim de lista/idle não garantem Commit/Pop/publicação/retirada. Fechar ordem entre os caminhos e gatilho de
  progresso independente de comando futuro. 7.5.7 + 7.5.9 ainda não liberado; nenhum código 7.5 entregue.
  Redução serial, 256/8 e caminho CPU especial não reabertos. Identidade das amostras retidas é atendida
  condicionalmente a B1/B2; flag final CPU não prova aposentadoria global dos streamers.
- **Verificação desta entrega:** somente leitura dos diffs, relatos e arquitetura/código adjacente. No 7.5,
  suspeitas de mistura cedo/adiado e de enfileiramento sem gatilho motivaram seguir callbacks, invalidação,
  fim de lista/idle e fencing; contraexemplos deduzidos, não reproduzidos. Contagens relatadas conferidas,
  sem executar. Nenhum build/harness/sonda executável/mutante/sanitizer/MSVC/Vulkan/jogo/A/B/consulta externa.
  Diff check limpo; linha append-only no validation-log. Só docs mudados. Pareceres anteriores preservados
  nos planos; estado de fechamento anterior de K1/A3/A4/7.5 acima substituído pelos pareceres novos.

- **Deltas T1-B1/G3 aprovados, sem [B] novo:** `cae1b51`, `99cfb8e`, `b194d47`, relato `18849a3`.
  Parecer `test-suite-health.md` **T1.6**, `e574c9e`; fechamento **T1.4** (`21c1f7b`).
  **T1-B1 encerrado:** make/-MMD, remoção de restos e falha de compile propagada, runner constrói antes.
  **G3-B1/B2 encerrados:** descriptor local, mesmas transições, sem poda, teto de entradas com erro antes
  de criar/ler/liberar a requisição recusada; posse existente mantida. Os bloqueantes anteriores e o
  rascunho substituído permanecem em T1.3/T1.2, não são pendências atuais de código.
- **[D] de T1.6:** wrapper preliminar saía 1 em erro; correção posterior registrada como `02abcbc`
  no validation-log (não reavaliada nesta rodada, restrita a 7.5).
  Recusa de QMD encadeado não desfaz efeitos dos anteriores; teste/relato explicitam o escopo.
  32 MiB MSVC é estimativa, não limite de bytes comprovado; a sonda diferencial é só relatada.
  Ligação IR continua parcial; SIGSEGV/UDP seguem com os limites já registrados em T1.3.
- **Verificação:** O2 superficial do arquivo puro native_semaphore: **12 casos/8865 asserções**, sem
  avisos; quatro padrões únicos. Sonda isolada confirmou status 1 do wrapper quando o build retorna 2.
  Sem repetir IR completo, mutantes/sanitizers/diferencial; kepler_compute.cpp só lido.
  Na revisão T1.6 pendiam Windows/A/B; registros posteriores no validation-log apontam T1.8/T1.9:
  A/B FE alternado contra **21c1f7b**, 0 history limit; suíte 772 casos/769 passam/3 shouldfail,
  marco avançado pelo planejador. Esses logs/resultados não foram reanalisados nesta tarefa. UDP
  continua pendência separada. Parecer T1.6 preservado; não reabrir T1/G3 na investigação 7.5.

- **S1 [B1] encerrado:** `29f34a6` aprovado no delta, S1.4 conferido; parecer S1.5 (`dc97953`).
  Só S32 INC/DEC volta a ser rejeitado; U32 e F32 inalterados. Padrões accept-any-type/f32-any-operation
  mantêm o efeito; mutante novo cobre a restrição S32. O2 superficial [red-type]: 3 casos/61 asserções,
  passa. Mutantes/sanitizers não repetidos sem suspeita; relato 0/3 e seis kills conferido por leitura.
  Sem MSVC/jogo/A/B naquela revisão. Windows posterior registrado pelo planejador na subseção
  “S1.5 Validação no Windows” (9ca9341: MSVC 3/61, FE 200 s sem rejeição, limites visuais/shader
  declarados); zip não reanalisado nesta rodada. Suíte completa agora é T1; S2 legado permanece separado.
  Registro append-only em history/validation-log.md.

- **7.8 diagnóstico aprovado por leitura, sem [B]** (`16681b8`, `54dc270`, `ebbc726`): inventário 7.8.4,
  registro append-only em `history/validation-log.md`. Captura das fences por valor/span e log no ~Impl
  conferidos; encerramento normal une GPU e fecha serviços antes do reset. Windows 7.8.3 já registra build
  e zeros nas cenas, mas não exercitou warning/resumo de divergência; zip não reanalisado nesta revisão.
  **[D]** tokens/caminho não provam corrida: troca do split/handoff podem dar falso positivo.
  **[D]** RecordOwner também ocorre por draw: corrigir “fora do caminho de draw” e observar custo na próxima
  medição conjunta, sem rodada exclusiva nova. **[D]** runner staging preservado na extração para header_mutants:
  tabela/exercise conferidos por AST, classificador intacto. Não repetidos harnesses por ausência de suspeita
  concreta, conforme Quando testar; relato 51/4429 e mutações conferido por leitura. Sem sondagem executável.
  Docs posteriores aa9b2ad/501be05 preservados naquela revisão; S1 tem parecer posterior acima.

- **Diff 544c4fd..3d11fe6 revisto em rodada única:** inventário **7.7.7**, histórico 18.
  **B1 retirado como bloqueante** na contestação (7.7.9, `5fcd9bc`): `37ef65a` aceito quanto a B1,
  com lifetime síncrono condicionado ao ownership serial quando Composite roda na thread da GPU.
  Não achei janela TickFrame entre Finish e última leitura nessa condição. Os callbacks fora dela
  continuam [D] no item “Dono do Composite”, diagnóstico primeiro, conforme 7.7.8; risco preexistente,
  sem ampliação pelo descritor. Não é garantia global nem conserto do dono; B1 original preservado como retirado.
  **[B2] Encerrado** no delta `03a8162`/`d61c333` (7.7.10, `197f981`): classificador comum idêntico
  por AST ao da L4; throw puro recusado com saída 2. Controles 10/10; L4 baseline 0/40, 35/35 mutações,
  182 combinações e listas ordenadas idênticas ao histórico; staging controle 0/12, sete mutações por
  asserção (1,5,2,3,5,2,2 casos). GCC 14.2.0/Catch2 3.8.1 fixed42. Sem revisão do resto de 7.7 ou B1.
  **[D1] `3d11fe6`:** relato/contagens conferidos; restrição de lifetime resolvida documentalmente em 7.7.9. Demais pontos do descritor fiéis por leitura; sem reabrir mecanismo fora de AGENTS 2.
- **Execução independente:** FrameStats O2/TSan/ASan+UBSan, **45/4390** em cada; mutantes reais
  sete derrubados por asserção (1,5,2,3,5,2,2 casos), controle 0/12. Windows gates em 7.7.7 [D3]:
  build, linhas FE/Pokopia e A/B contra a625ee8^; [invalidate] Windows 9 casos (12 Linux, 3 mortes POSIX).
  Sem MSVC/jogo/A/B na nuvem. A2.1 mantém o aceite estático separado e não foi reaberta.
- **Rumo após L4 e ideias de CPU:** revisão de `architecture-plan.md` 5.2 concluída em `637f0d8`. Direção aceita
  com ajustes, sem liberar implementação da reescrita: A3/A4 juntos num consumidor real; pacote de draw na mesma
  thread antes de concorrência; A5 e servidor completo A6 opcionais. Evidências, critérios e ordem em 5.2.1–5.2.2.
  Só docs, código conferido por leitura, `git diff --check` limpo; sem harness, jogo, MSVC ou medição nova.
- **L4 onda 1:** produção, R1/R2 e C4388 aceitos (5.16/5.19). `7fc2d7f` calibra o protocolo corretamente;
  reproduzidos 10/10 controles, baseline 0/40, 35/35 mutações/182 derrubadas com listas idênticas, e harness
  6 × 38/304 + 15 processos + D2. Windows: perfis, A/B e MSVC concluídos pelo usuário (5.17).
- **R3 aprovado; marco L4 onda 1 vencido** (`l4-policy-design.md` 5.20; histórico 15). `2bd7419`:
  sucesso CLI 0; teste falho (42), seleção vazia (2) e cenário falho (3) saem 1. Log salvo,
  ambiente restaurado e menu chega à segunda iteração após falha, verificados em PowerShell 7.5.4 Linux
  com comandos de controle. 5.1 só lido; nenhum jogo/A/B repetido. Controle com script anterior falha
  na exigência de status 1. Usuário fará avanço do `main` e redução dos perfis; esta revisão só publica docs.
- **Desenho da L4** aprovado com ajustes (`fb3182f`, contrato em 5.14).
- **CI Linux:** `ce2bac0` aprovado no diff (histórico 10); falta ler a execução real (`12c3db1` acrescentou o xvfb).
- **Pareceres vigentes de itens fechados:** T4.3 `t4-coherence-fix-plan.md` 11.7 (desenho 11.5.11); T4.2 10.7 e 10.9
  (desenho 10.5.13); renome no histórico 1 (aceite: instalação nova e modo portátil; C1 não bloqueia).
- **Documentos do revisor em vigor:** `implementation-plan-audit.md` (A1–A7 e a tabela de critérios),
  `ocarina-lichii-adaptation-study.md`, `model-selection.md`.

## 2. Leitura para continuar

Pedido atual encerrado: native-shader-gaps.md **S10.5/S10.6 e S11.1/S11.2**, hmma-design.md,
history/coder-s11-deltas-validation.md e game-notes.md **G1.2/G1.3**.
Para o delta, ler esses pareceres e apenas os caminhos tocados pela correção. S7-B1 é fila anterior,
`history/review-queue-2026-11-08.md` **7**, não foi reavaliado nesta rodada.


`AGENTS.md`; este handoff; `ocarina-plan.md` **O1.4/O1.3/O1.2** para os gates do K1;
`gpu-produced-data-plan.md` **13.20/13.19**, deixas de **13.18** e fechamento **13.13/13.15** para A3/A4;
`gpu-contract-inventory.md` **7.5.10**, proposta **7.5.9**, lacuna **7.5.8** e fechamento **7.5.7** para o delta.
O mecanismo 7.5.3 itens 1–6/7.5.5 só precisa ser relido se a correção tocar nele.
`history/validation-log.md` registra execuções e omissões. Demais itens: usar só os ponteiros do estado acima
quando voltarem a ser tarefa; não reler/reabrir os marcos encerrados por hábito.

## 3. Próximo passo

Pedido atual encerrado: consolidar os gates Windows já definidos, sem repetir a revisão dos três
[B] encerrados. Planejador decidir pedido próprio para a interface Workgroup em SPIR-V 1.3 e
reparo do anchor gather; registrar como pendentes as medidas integrais de shaders e o A/B S11.
O1h e S6 reconferido aguardam revisão própria, não receberam aceite automático por este lote.

Fila anterior S7-B1: ajustar o grau da evidência e comparar endereço/valor/cardinalidade, com sensibilidade a
destino permutado/store omitido ou duplicado. S9/O1g têm bloqueantes anteriores encerrados; não repetir
essas revisões completas. Gates O1g/S9 mantidos, inclusive gav1 até o A/B.


Fila anterior, independente desses lotes:

Planejador: conferir os dois [B] de 7.5.10 e fechar o delta de ordem/publicação e progresso; devolver só esse
delta e o que tocar ao revisor antes de implementar. Não executar 7.5 pelo fechamento incompleto nem declarar
o contador corrigido. Código K1 e delta B1/B2 A3/A4 já têm aceite estático.
Windows: consolidar build/testes e gates descritos em O1.3/O1.4 e 13.18/13.20; A/B FE cmd desligado contra
489357f e Bananza opt-in medem coisas distintas. Não reexecutar teste profundo por rotina. Não liberar a 4.2
nem tratar boot do Ocarina como já demonstrado. Retorno A3/A4 só por delta novo ou evidência dos gates.

## 4. Decisões que valem para as próximas revisões

- Desde 2026-11-08 (`AGENTS.md` 2): desenho de contrato em rodada única, achados rotulados [B]/[D], todos os
  bloqueantes juntos; volta só o delta nos gatilhos; sem recomendação de modelo/esforço (`model-selection.md` retirado).

- R1/R2/R3 encerrados; marco L4 onda 1 vencido (5.20). Validações Windows concluídas em 5.17 e
  mantidas; limites de coerência e orçamento medido continuam declarados.
- `Composite`/scheduler: ownership aberto; H2a na mesma submissão continua hipótese. Qualquer mudança no dono do
  scheduler passa por esse item antes.
- Exigir receitas de emissão usadas na produção, oráculos independentes e autotestes das dependências; a gravação
  Vulkan real continua com limite de leitura e build declarado.
- Uma rodada por braço é triagem; aceite pede repetição alternada quando o resultado decide algo.
- O legado é referência diferencial, não prova de correção; capturas que mudam sincronização têm classe de contrato.
- `OnCPUWrite` também muda rastreio; bitmap não retira sozinho seu lock. Os 80% antigos de macro no ring incluem
  draws; não estimar ganho de HLE por esse total. Premissas retiradas registradas em `architecture-plan.md` 5.2.2.
