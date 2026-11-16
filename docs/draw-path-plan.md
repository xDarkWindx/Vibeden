# Caminho do draw: plano

Plano do trabalho grande de desempenho na thread de trás: o draw guardado, as escritas de registrador em bloco e os
custos fixos por draw. A ordem entre este e os outros itens está em `plan.md`; a medida que o motiva, em
`speed-round.md` V10.1 a V10.6. Estado: **rascunho para o usuário e para o revisor**; nada daqui foi ao codador além
da medida (DP0). Revisão arquitetural de 2026-11-14: separação de responsabilidades, Regra da Dependência e camadas
concêntricas (3.1 a 3.3). São requisitos propostos para o desenho fechado; não há ganho nem integração demonstrados.
As versões anteriores das seções 2 a 7, 9 e 10 estão em `history/draw-path-plan-record.md`.

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| DP0 | medida: contadores do caminho do draw e simulação das formas de guardar | `encerrado`: rodada e recorte por tabela lidos (7.3) | 7.3 |
| DP1 | geração por slot nos caches (view, imagem, sampler, buffer) | `em desenho` | 4.2, 7 |
| DP2 | draw guardado, seção de texturas | `em desenho`, adiado: o recorte por tabela só passa o portão no Ocarina (7.3) | 4, 7.3 |
| DP3 | draw guardado, seções de storage e de buffers | `em desenho`; espera DP2 no Windows | 4.4, 7 |
| DP4 | uniformes: cópia de bytes iguais pulada; tradução do endereço | `aberto`; espera DP0 | 6, 7 |
| DP5 | escritas de macro em bloco | `em desenho` (pré-desenho em `ocarina-walk-design.md` 5); espera DP0 | 5, 7 |
| DP6 | custos fixos por draw (filtro do `FlushCaching`, chave do pipeline, LRU) | `aberto`; espera DP0 | 6, 7 |
| E2a | escritas do jogo: a resposta "segurada" sem a trava dos caches | medido no FE (15): ~10% sem estatísticas; padrão `mirror` no `dev` (`35d99b41`); A/B e revisão em lote devidos | 11, 15 |
| DT | arrays de tabela de textura em descriptor set próprio, guardado por array | `em desenho` (rascunho para o revisor) | 12 |
| GW | medida: esperas de GPU fora da trás por origem | `encerrado`: são fences da frente (15) | 13, 15 |
| MD | leituras de memória de macro sem o dreno (desenho próprio) | padrão `snapshot` no `dev`; medido (19): 93% sem dreno, ~1 FPS no Ocarina, FE 25 → 28 junto com `mirror`; `verify` nos outros jogos, A/B e revisão em lote devidos | 14, 14.4, 19 |
| ED | declaração do que cada entrada do anel escreve, como tabela única para MD, UM e barreiras | `aberto`; primeira versão: a tabela do relato de MD-0 (registro, 14.2) e as classes de 14 | 3.4 |
| FA | arena por quadro para os temporários por draw da trás | `aberto`; localizada, depois dos protótipos | 3.4 |
| CL1 | cortes locais 1 (`draw_shortcuts`) | medido (19): 0 diferenças; o preparo do draw é caminho crítico (21), ganho em quadro a medir no A/B | registro 18.2, 18.4; 19, 21 |
| GC | leitura de relógio do jogo sem as barreiras (`guest_counter_read`) e contadores dos callbacks por núcleo | medido (21): o núcleo 0 gira em espera, 8 milhões de leituras/s; A/B de `plain` contra `fenced` devido | 19.1, 21 |
| ID | invalidação que não muda nada sem as duas travas (`quiet_invalidations`) | medido (22): 0 divergências; trás −2,7 ms por quadro entre builds; A/B no mesmo build devido | 20.1, 20.4, 22 |
| PD | o draw em paralelo: lados de textura e de buffer (PD-0 medida, PD-1), estado como dado (ST-1), pacote de draw (PD-2) | `em desenho` (24); PD-0 `entregue` (24.2): espera uma rodada do Windows | 24, 24.2 |
| RF | leitura do jogo em página de cache sem o caminho lento | `encerrado`: desligar `use_reactive_flushing` piora e quebra a imagem; as leituras são laço de espera | 20.2, 21 |
| RR1 | escritas de registrador 1 (`ring_shortcuts`): macro sem efeito pelo caminho curto; palavra de uniforme com tradução guardada e sem acumular página quieta; report sem alocação (captura de 56 bytes) | `entregue` (23.1); A/B contra `off` e `self-check disagreements 0` devidos no Windows | 23, 23.1 |

## 1. Problema (medido; Ocarina parado na sacada, `dev` `3e19b3f`, partida `105948`, uma partida)

- A trás trabalha ~42 ms num quadro de 51 ms: **preparar o draw 19,9 ms** (7,96 µs × 2.521 draws) e **aplicar
  escritas de registrador 10,3 ms** (~45 escritas de macro por draw); clear 4,4, compute 3,6, upload inline 2,7.
- No draw, em µs: ler handles 1,50; resolver views 1,13; ligar uniformes 1,12; localizar buffers 0,89; storage 0,80;
  descritores de imagem 0,56; invalidações acumuladas 0,55; o resto 1,41.
- A cadeia frente/trás é quase serial (`perf-ledger.md` 8.5): cada microssegundo da trás entra no quadro. A referência
  faz o mesmo trabalho com ~10,4 µs por draw contra 15 a 17 aqui (`perf-ledger.md` 2, "Noite de 2026-11-12").
- **Varia com a cena e com o jogo:** as tabelas de handle repetem os bytes em 100% dos downloads na sacada e em 0% na
  cabana (`findings.md`); o FE liga bancos de ~2.950 entradas. Nenhuma decisão daqui se apoia num jogo só.

O levantamento "o que existe e o que falta" (rótulo 2) e os rascunhos de DP5 e de DP4/DP6 (rótulos 5 e 6) estão no
registro; os itens seguem no quadro acima.

## 3. Princípios, e o mecanismo que cada um vira

Os do usuário (2026-11-14): confiável, fácil de adaptar e de mudar, veloz; velocidade é a prioridade e, onde houver
colisão medida, uma política escolhe (`AGENTS.md` 4.1). Mais `architecture-plan.md` 0, 2.1 e os contratos de 2.2.
A revisão aplica os princípios do texto anexado ao emulador, preservando a semântica de comandos e os donos existentes.

| Princípio | Decisão proposta | Custo e prova exigida |
| --- | --- | --- |
| Separação de responsabilidades | armazenamento possui os dados; funções decidem validade; caso de uso coordena; adaptadores executam efeitos | inventário de efeitos e teste diferencial, incluindo a ordem |
| Regra da Dependência | dependências de código apontam para dentro; contratos pertencem a quem precisa deles | núcleo compila sem Vulkan, caches concretos, logger ou registro L4 |
| Camadas concêntricas | regras e valores no centro; caso de uso, adaptadores e composição ao redor (3.1) | nenhuma nova hierarquia virtual obrigatória no caminho quente |
| Validade por conteúdo | acerto compara bytes efetivamente usados e gerações, não só notificações | custo da captura/observação/validação medido; ~0,1 µs é hipótese, não orçamento confirmado |
| Semântica única | falta e modo `off` usam o mesmo construtor; `verify` usa esse caminho como referência | regra nova entra uma vez, com captura automática das dependências |
| Identidade estável | índice e geração por slot, com domínio do cache/canal | custo por slot e por consulta medido; wrap/reuso sem aceitar identidade antiga |
| Localidade e limite | blocos contíguos limitados; estado explícito entregue às funções | teto por pipeline e sessão; sem alocação por draw após aquecimento |

### 3.1 Camadas concêntricas e direção das dependências

Os círculos abaixo descrevem **dependência de código**. L0 a L6 de `architecture-plan.md` 3 descrevem áreas funcionais;
não são níveis de inclusão nem uma sequência para este draw. Memória, sincronização e apresentação continuam com seus
contratos e donos; não são substituídos por estes círculos.

| Círculo (de dentro para fora) | Responsabilidade | Pode conhecer | Não pode conhecer |
| --- | --- | --- | --- |
| Núcleo de regras e dados | valores do estado, testemunhas, referências tipadas, comparação, motivos de falta e limites | tipos comuns, bytes possuídos, spans com validade delimitada | Vulkan, pipeline concreto, ponteiro persistente de host, cache concreto, locks, ambiente e log |
| Caso de uso do draw | escolher acerto/falta, chamar resolver, validar e aplicar; decidir descarte e modo `verify` | núcleo e contratos de leitura/recursos/execução que ele próprio define | `vk::*`, layout de descriptor buffer, internals dos caches e leitura de `EDEN_POLICY` |
| Adaptadores | capturar estado do motor; ler memória; resolver recursos; executar preparação, barreiras e emissão; formatar diagnóstico | contratos internos e implementações existentes de memória, caches e backend | decidir uma segunda regra de validade ou uma política por título |
| Composição e infraestrutura | conectar adaptadores, política efetiva, pipeline, armazenamento e fim de sessão | todos os contratos necessários à montagem | empurrar tipos concretos para a API interna |

Dependências de código permitidas: **composição → adaptadores → contratos do caso de uso → núcleo**; o caso de uso
também depende do núcleo. Uma chamada do caso de uso ao adaptador atravessa um contrato definido dentro: fluxo de
execução para fora não cria dependência de código para fora. Os adaptadores de memória, recursos e Vulkan são pares,
coordenados pelo caso de uso; não ganham dependências circulares entre si.

Aplicação mínima em C++: valores e funções/templates onde bastarem, contratos pequenos por capacidade. Injeção na
montagem por referência ou parâmetro de template; não exige interface virtual, service locator, novo ECS ou nova RHI.
Os nomes e arquivos dos contratos fecham por etapa após a revisão, reaproveitando os pontos da seção 2.

### 3.2 Fronteiras: dados, contratos e propriedade

| Fronteira | Entrada e saída propostas | Quem possui e o que garante |
| --- | --- | --- |
| Leitura com captura | estado/faixas solicitadas → bytes observados, dependências e condição de leitura | adaptador usa a autoridade atual de memória/coerência; cópia retida pertence ao pacote; não devolve ponteiro de host persistente ao núcleo |
| Consulta de recursos | referência tipada (domínio, índice, geração) → vivo/inválido e versão pertinente | cache possui slot e geração; consulta não prepara nem toca LRU; reuso, reset e troca de canal não ressuscitam referência antiga |
| Resolução | entradas observadas → descrição lógica da seção e testemunhas, ou motivo de não guardar | caminho atual, separado de seus efeitos por uso; criação de recurso permanece no cache e pode ter efeitos de manutenção |
| Aplicação | descrição lógica validada e contexto deste uso → resultado ou erro | adaptadores chamam as operações existentes de coerência e backend, na ordem exigida; erro nunca vira acerto |
| Observação | resultado/motivo → contadores e log | adaptador externo; o núcleo devolve valores, sem consultar `BackStats::Enabled()` nem o logger |

O pacote interno descreve referências, bindings, faixas e acessos de leitura/escrita em tipos neutros. Bytes de
`VkDescriptor*`, handles Vulkan, endereços e offsets com lifetime da API são artefatos do adaptador Vulkan, guardados
fora do pacote lógico. Seus carimbos próprios de validade e aposentadoria são obrigatórios se forem reutilizados.
Não se cria um IR gráfico universal: só se representa o necessário à seção otimizada.

O armazenamento é explícito e mutável; validar é função das testemunhas e dos fatos observados, sem I/O nem efeitos.
Obter fatos pode consultar memória e caches sob o contrato de leitura. Resolver e aplicar têm estado e efeitos nos
adaptadores; chamá-los de funções puras seria incorreto. A captura registra cada leitura sem impor despacho virtual.
A política efetiva chega como valor ao caso de uso; os círculos internos não leem variáveis de ambiente.

### 3.3 Regras de evolução e critérios arquiteturais

- Alterar Vulkan muda o adaptador e a composição; alterar a validade muda o contrato responsável e seus casos. Uma
  regra do hardware descoberta por um jogo entra no construtor/contrato existente, nunca em outro caminho por título.
- Dependências de uma seção são dados explícitos. DP2 não introduz frame graph para reordenar comandos: barreiras,
  feedback, aliases, queries e comandos continuam respeitando a ordem do hardware emulado.
- O desenho fechado de cada etapa lista tipos que cruzam fronteiras, donos, locks, lifetime, erro, caminho afetado
  e custo desligado. Falta de testemunha torna a seção não guardável e executa o caminho atual com motivo contado.
- A compilação dos casos reais do núcleo sem backend e o exame dos includes/assinaturas conferem a direção das
  dependências. Stubs de Vulkan ou réplicas da validação não provam essa separação.

### 3.4 Os princípios do texto aplicados aos itens de agora (planejador, 2026-11-15; pedido do usuário)

O emulador não escolhe a cena nem a ordem: o jogo manda os comandos. Cada princípio entra onde muda custo ou risco
medido, e a tabela diz também onde **não** entra.

| Princípio | Onde entra | O que fica de fora, e por quê |
| --- | --- | --- |
| Dados contíguos (DOD) | tabelas de tamanho fixo e mapeamento direto no que roda por draw ou por escrita: escritas anotadas e fotos de MD, espelho de E2a, palavras de descritor por array em DT, blocos importados de UM como (índice, offset) | um ECS geral: não há entidades para compor, o estado é o do hardware emulado |
| Alocadores próprios | **FA (item novo):** arena por quadro para os temporários por draw da trás (o perfil mostra ~2% da trás no alocador do sistema no Ocarina e ~1% zerando vetores no FE); pool por pipeline para os sets de DT | trocar o alocador global |
| Tarefas em paralelo | compilação de shaders e decodificação de texturas, que já são tarefas; preparar draws em paralelo só depois que o draw for um pacote imutável e a trás voltar a ser o limite | paralelizar a aplicação de comandos: a ordem é do hardware |
| Handles com geração | blocos importados de UM e sets guardados de DT referidos por índice e geração; os caches continuam donos (DP1 quando um consumidor precisar) | geração em todo slot agora: custa em todos os caminhos sem consumidor que a use |
| Fronteira imutável entre simulação e renderização | a frente é a simulação do processador de comandos, a trás é a renderização: o anel é o instantâneo. MD formaliza o que a frente pode ler (só o que é dela e o que a trás publica sem trava); a regra "a frente não consulta caches" é esse princípio | triple buffering de quadro: o jogo já controla o seu |
| Contratos conferíveis | os modos `verify` de E2a e de MD e as conferências de UM-2 rodam só quando pedidos; `ASSERT` de desenvolvimento nos invariantes novos | — |
| Grafo declarativo de leituras e escritas | **ED (item novo): toda entrada do anel declara o que escreve** (faixa conhecida, sem faixa, só cache, nada). A tabela de 14.2 é a primeira versão; MD decide dreno por ela, UM decide o que precisa de cópia por ela, e as barreiras do Vulkan passam a sair dela em vez de serem postas à mão por caminho | reordenar passes: a ordem dos comandos é exata (3.3) |
| Passo de tempo fixo | — | não se aplica: o tempo é do jogo; a apresentação já é desacoplada |
| Degradação com fallback | caminho de cópia de hoje quando o import de UM falha ou a faixa não é elegível; view nula tipada; draw recusado com contador | falha silenciosa: toda queda para o fallback é contada (`AGENTS.md` 5.1) |
| Orientado a dados | escolhas na L4 (`EDEN_POLICY`) e perfis por título como dado; classes de entrada de ED como tabela, não como `if` espalhado | — |
| Sistemas sem estado | núcleo puro com o estado entregue por parâmetro e testado sem backend (`macro_read_sim.h`, `held_write_answer.h`, `draw_path_stats.h`): é a forma de todo item novo | recarga de módulo em execução |
| RHI enxuta | o que é do Vulkan fica no adaptador (3.1, 3.2): handles, pools, import de memória; o núcleo fala em faixas e índices | um segundo backend novo |

## 4. O draw guardado

Adiado em 7.5 (o custo está nos draws com tabela e na cadeia, não na falta de memória do draw). O rascunho do
mecanismo (três operações, testemunhas, onde mora, seções, conferência e política) está no registro, rótulos 4.1 a
4.6; volta para cá se DP2 for retomado.

## 7. Etapas, portões e o que cada rodada decide

| Etapa | Classe | Portão (o que precisa estar medido) | Teto de ganho (hipótese; por draw, vezes a taxa de acerto) |
| --- | --- | --- | --- |
| DP0: contadores (V10.3) e **simulação** | localizada, só estatística | build MSVC do `dev` | nenhum; decide o resto |
| DP1: geração por slot | contrato (dono: os caches) | desenho revisto de identidade, descarte e wrap; comportamento de draw preservado | nenhum; habilita |
| DP2: seção de texturas | contrato | recorrência simulada ≥ ~50% em pelo menos dois jogos; contrato de leitura e efeitos fechado | ~2,7 µs |
| DP3: storage e buffers | contrato | DP2 limpo no `verify`; acerto simulado das seções | ~1,3 µs |
| DP4: uniformes | contrato (toca T4.3) | bytes iguais ≥ ~30%, ou falta por endereço dominante | ~1 µs |
| DP5: macro em bloco | contrato (comandos exatos) | parcela fora da máscara e corridas que paguem o bloco | (ns por entrada − ns no bloco) × escritas; até ~5 ms por quadro |
| DP6: custos fixos | classe por efeito; LRU/chave podem ser contrato; um commit por item | a linha de cada um e prova da semântica preservada | ~0,5 a 1 µs |

- **Simulação (o que falta em DP0):** com as estatísticas ligadas, por pipeline e por seção, uma lista dos últimos 8
  hashes distintos; a cada draw conta em que posição o hash atual estava (1, até 2, até 4, até 8, fora). Dá a taxa de
  recorrência estimada para 1, 2, 4 ou 8 resultados por pipeline. Mais a recorrência entre quadros (o hash apareceu no
  quadro anterior). É estimativa: colisão, testemunhas ausentes e recurso invalidado podem reduzir o acerto real;
  hashes iguais não autorizam reutilizar nada. Uma linha de log; o custo é da partida de medida.
- **Rodada de DP0:** Ocarina na sacada (a cabana saiu: usuário, 2026-11-14), FE na praça, Bananza na caverna, uma partida de cada com
  `EDEN_BACK_THREAD_STATS=3` e `EDEN_TEXTURE_TABLE_STATS=1`. Não valem como medida de velocidade.
- **Ordem:** DP0 agora; DP1 prepara-se em paralelo à medida, após revisão do seu contrato; depois o maior entre DP2
  e DP5 pela medida; DP3, DP4 e DP6 conforme portões. DP2/DP3 usam `verify`; demais etapas usam seu teste diferencial.
  Cada mudança de comportamento/custo pede build do usuário e A/B pertinente, no mesmo dia.
- **Portão arquitetural comum:** cada fechamento traz a matriz de fronteiras de 3.2 aplicada à seção, lista de efeitos
  em ordem, limites numéricos, erro, custo desligado e prova de que o núcleo compila sem backend. O plano continua em
  desenho até a revisão; DP0 já especificado abaixo continua somente estatística, sem implantar a arquitetura inteira.
- **Conta de teto, não previsão:** DP2 e DP3 a 80% de acerto, DP5 e DP6 no meio da faixa: ~12 a 15 ms dos 51 da sacada.

**DP0, resumo (leitura completa no registro, rótulo 7.3):** texturas e storage repetem em 75 a 98% dos draws contra o
último draw do mesmo pipeline, uniformes em 6 a 44% e o draw inteiro em 5 a 28%: seções sim, draw inteiro não. O tempo
de texturas está nos draws com tabela compacta (80% no Ocarina, 83% no FE; o Bananza não tem); só neles, o acerto é
54 a 70% no Ocarina e 23 a 45% no FE. Corridas de escrita de macro de ~2,2. O filtro do `FlushCaching` não se aplica
(100% dos lotes tocam buffer registrado).

## 11. E2a: a resposta "segurada" sem a trava dos caches (planejador, 2026-11-15; rascunho para o revisor; sobre `b1c6ec60`)

**Classe:** contrato (sincronização entre as threads do jogo e a trás). **Estado:** `em desenho`. O protótipo entra
no `dev` como experimento declarado com padrão `lock` (nada muda sem a chave), para um build só do usuário trazer a
medida por núcleo e o A/B; o revisor recebe desenho e diff juntos, e o padrão só muda depois disso.

**Problema (medido em 7.4; caminho verificado no código, levantamento de subagente conferido nos pontos citados).**
Toda escrita do jogo em página de cache da GPU, fora da última página segurada do núcleo, entra em
`RasterizerVulkan::OnCPUWrite`, pega `buffer_cache.mutex` e pergunta a `BufferCache::OnCPUWrite`. No FE: 100 mil/s
respondem "segurada" (uma trava) e 23 mil/s "escrita" (duas travas, a de buffers e a de texturas): 146 mil travas/s
contra uma trás que segura as duas 40% do tempo. A resposta "segurada" só lê `IsRegionRegistered` e
`memory_tracker.IsRegionGpuModified`, e depois da trava solta o núcleo faz `Collect`, que não usa trava.

**O que já foi tentado, e por que isto é outra coisa.** `EDEN_CPU_WRITE_PAGES=16` (`back-thread-split-plan.md` 3.13)
lembrava 16 páginas por núcleo e segurava sem perguntar: 140 → 31 mil travas/s, +2,5% de draws/s, e o usuário viu o
jogo "parecer 10 FPS". Ele **adivinhava** a resposta e segurava escritas em páginas que tinham deixado de ser da GPU.
Na época a trás era o limite (43 ms por quadro); hoje ela tem folga (7.4). O Fritchii (`a34e72fe`, `e423d1bd`,
`c737012e`; `docs/reference/fritchii-v5.8.4-4f5c531`) segura **toda** escrita sem perguntar (EXP35=2), só em título de
Switch 2: muda quando a escrita chega aos caches, precisou depois de uma barreira para download que pousa sobre escrita
não aplicada, e liga por tipo de título. Não é seguido: aqui a resposta continua a mesma, só deixa de custar a trava.

**Mecanismo.**
1. **Espelho por página:** um mapa de bits atômico, 1 bit por página de 4 KiB do espaço de dispositivo (a granularidade
   do `WordManager`: `BYTES_PER_PAGE`), do buffer cache, na forma de `gpu_written_pages.h` com `Clear` (ampliar o que
   existe, não criar paralelo). **Invariante:** bit ligado ⇒ a página tem o bit GPU do tracker, está dentro de um
   buffer registrado e não é página de lista conhecida do `gpu_written_registry`. É conservador: bit desligado não
   afirma nada e cai na trava de hoje.
2. **Quem escreve:** só quem já tem `buffer_cache.mutex`, no mesmo trecho crítico da mudança que espelha. Liga: onde o
   tracker liga o bit GPU (`MarkRegionAsGpuModified`: `MarkWrittenBuffer` e `DMACopy`), para as páginas dentro de buffer
   registrado e fora de lista. Desliga: onde o tracker limpa o bit GPU (`ForEachDownloadRange` com `clear`,
   `ForEachDownloadRangeAndClear`, `UnmarkRegionAsGpuModified`), ao tirar o registro de um buffer (a faixa dele) e ao
   registrar página de lista. O espelho fica junto do tracker para toda mutação do bit GPU passar por um lugar só.
3. **Quem lê:** a thread do jogo, em `HandleRasterizerWrite`, antes de `OnCPUWrite`: se **todas** as páginas da escrita
   têm o bit, o resultado é "segurada" (o mesmo `last_address`, o mesmo `Collect`); senão, o caminho de hoje. Leitura
   relaxada, sem trava. A consulta chega pelo GPU ao rasterizador como chamada que só lê o mapa.
4. **Por que é a mesma resposta.** Buffers são alinhados a 64 KiB (`CACHING_PAGEBITS`), então página de 4 KiB com bit
   GPU dentro de buffer registrado está inteira dentro dele: `IsRegionRegistered` e `IsRegionGpuModified` valem para
   qualquer faixa da página. A corrida que sobra (a trás limpa o bit entre a leitura e o `Collect`) já existe hoje
   entre soltar a trava e o `Collect`; `CachedWriteMemory` já trata a escrita segurada cuja região deixou de ser da GPU.
5. **Política L4** `held_write_answer = lock | mirror`, **experimento declarado** (`AGENTS.md` 4): padrão `lock`, em que
   nada muda (o espelho nem é mantido); `mirror` é o braço novo do A/B. Destino: virar o padrão depois da revisão do
   desenho e do diff e do A/B no FE, ou sair do código. Em `mirror` a memória de uma página por núcleo
   (`last_address`, que nunca é invalidada) não é usada: o espelho é a resposta, e o que ele não afirma vai à trava.
6. **Contadores (não falha em silêncio):** "segurada" continua contada; soma-se quantas saíram do espelho. Com
   `verify` nas estatísticas, o acerto do espelho também pega a trava e faz a mesma pergunta por uma consulta sem
   efeito (não por `OnCPUWrite`, que aplicaria a escrita): divergência contada e logada (só a corrida do item 4 a
   explica; esperado perto de zero).

**Conferido no código (planejador, `a6f9262e`):** `WordManager` tem 1 bit GPU por página de 4 KiB (`BYTES_PER_PAGE`);
`IsRegionGpuModified` responde "algum bit GPU na faixa, fora das páginas com o bit Untracked" (correção do
codador em 11.3: o espelho segue essa resposta efetiva e também é limpo quando uma marca de CPU esconde o bit GPU); buffers nascem alinhados a `CACHING_PAGESIZE` (64 KiB, ou 4 KiB
com `YUZU_LEGACY`) em `CreateBuffer`; o bit GPU só é ligado por `MarkWrittenBuffer` e `DMACopy` e limpo pelas três
funções do tracker citadas; o registro sai em `ChangeRegister<false>`; página de lista entra por
`RegisterGpuWrittenListPages` e se consulta por `IsListPage`; na resposta "segurada" a trava só serve às duas
leituras e ao contador de lista (`CpuWriteOverListWords`), que fica exato porque página de lista não entra no espelho.

**Donos, threads, lifetime, erro.** Dono: o buffer cache (vive e morre com ele; as threads do jogo já chamam o GPU no
mesmo ponto hoje). Escritor: quem tem `buffer_cache.mutex`. Leitor: threads do jogo, relaxado. Endereço fora do mapa:
responde "não", cai na trava. W1 e P0 intactos (o `Collect` é o mesmo, por núcleo). A frente do split não ganha
consulta a cache. Comandos: nada muda; página de lista fica sempre na trava, com o contador de 15.13 como está.

**O que não muda:** as respostas "não registrada" e "escrita" (continuam na trava; são 46 mil travas/s no FE, item
seguinte se a medida pedir); a leitura do jogo (`GetFlushArea`); o grão de 4 B; quando as escritas seguradas são
aplicadas.

**Testes** (ampliar `memory-tracker-harness` e `storage-cache-harness`): sequência aleatória de marcar, baixar com
limpeza, registrar, tirar registro, registrar página de lista, com o oráculo "bit ⇒ resposta travada é segurada" em
toda página a cada passo; caso que prova que o bit liga (o caminho não é vazio); mutações: não limpar no download, não
limpar ao tirar o registro, ligar em página de lista, exigir uma página só numa escrita que cruza duas; TSan com
leitor e escritor.

**Aproveitar a obra:** leitura sem trava para página sem imagem e sem bit GPU (`a34e72fe`, `GetFlushArea`): fica para
depois, porque `NoteCpuRead` alimenta o copy-back em título de Switch 2 e as áreas de leitura por núcleo não têm
invalidação (a conferir; pode ser defeito vivo). A resposta "escrita" sem trava: depois, com a medida por núcleo.

**Medida e aceite (Windows, FE na praça, mesmo dia, `mirror` contra `lock`):** `Cache locks: OnCPUWrite` cai pela
parcela segurada (~100 mil/s); FPS e cauda; o usuário confere que o movimento não ficou irregular (o sintoma de 3.13);
Ocarina e Bananza sem piora. **Antes do código**, uma medida só de estatística: a espera de `OnCPUWrite` por núcleo
(7.4 soma todos); se o núcleo 0 esperar perto do que lhe falta de CPU no quadro (~19 ms), o ganho esperado é grande; se
esperar pouco, este item cai de prioridade. **O que derrubaria:** irregularidade vista de novo; divergência do
`verify` fora da corrida; a trava de "escrita" dominar a espera do núcleo 0.

O relato da medida por núcleo (a linha `Lock waits by guest core`, nível completo, grupo `held`) está no registro,
rótulo 11.2.

O relato do protótipo de E2a (os pontos que ligam e limpam o espelho, o texto das linhas, o que não compila na nuvem)
está no registro, rótulo 11.3.

Padrão `mirror` desde `35d99b41` (decisão de 15; `lock` selecionável com `EDEN_POLICY=held_write_answer=lock`).
Devido antes do `main`: A/B formal contra `lock` no FE, mais Ocarina e Bananza com `mirror`.
Voltaria a `lock`: movimento irregular no FE, defeito de imagem em outro jogo, divergência do `verify` fora da corrida.

## 12. DT: arrays de tabela em descriptor set próprio (planejador, 2026-11-15; rascunho de desenho curto para o revisor; sobre `9cf4ed0e`)

**Classe:** localizada com desenho curto (cria mecanismo e muda a saída da tradução; `docs/roles/planner.md` 2).
**Estado:** `em desenho`; não foi ao codador.

**Problema (medido, 7.5):** no FE, 6,9 mil draws/s ligam ~2.950 descritores de tabela em ~2,9 arrays. Os descritores
de cada array já são reaproveitados em 83% das vezes (`CompactTextureTable::descriptor_cache`, validado por carimbos de
views, de samplers e pela geração de views), mas são copiados para a fila do draw, comparados, guardados de novo e
reescritos pelo driver, porque o array mora no set 0 com os uniformes, que mudam a cada draw (`sets kept 0/s`).

**Mecanismo.**
1. **Tradução:** o descritor de textura com `buffer_source.enabled` (o array que o backend trata como tabela) recebe
   `DescriptorSet = 1 + n` e `Binding = 0`, com `n` contado entre os estágios do pipeline, até um limite que vem do
   perfil (`Profile`); acima do limite, e em compute, fica no set 0 como hoje. Limite 0 reproduz a saída de hoje.
2. **Layout:** `DescriptorLayoutBuilder` produz o layout do set 0 sem esses arrays e um layout por array; o set 0
   volta a caber no caminho de push quando tem até `maxPushDescriptors`. O limite é 0 quando o pipeline usaria
   descriptor buffer (os layouts de um pipeline não misturam os dois modos) ou quando `maxBoundDescriptorSets` não
   comporta.
3. **Set guardado por array:** junto de `descriptor_cache` fica o `VkDescriptorSet` escrito com aquelas palavras. Com
   o array reaproveitado como está (a condição `same_banks` de `PushImageDescriptors`, a mesma de hoje), o draw só
   liga o set. Com remendo ou falta, as palavras são refeitas como hoje, um set novo é alocado e escrito, e o antigo é
   aposentado pelo mecanismo de destruição adiada que já existe (um draw gravado pode ainda citá-lo). Os sets vêm de
   um pool próprio do pipeline, não do alocador por quadro.
4. **Ligação:** os sets de tabela são ligados numa chamada, a partir do set 1, quando mudam ou quando o pipeline é
   ligado. O estado de reescala por textura (`RescalingPushConstant`) continua vindo de `descriptor_cache.rescaled`.

**Donos, threads, lifetime, erro.** Tudo na trás, sob as travas de hoje; o set é do pipeline (morre com ele) e a
validade é a das palavras: carimbos e geração de views iguais. View ou sampler destruído muda a geração, e o set
antigo não é mais ligado. Falha de alocação do pool: não há caminho alternativo, porque o array
não está no set 0; o draw é recusado com erro contado e logado (como `Failed to reserve descriptor memory`).

**O que não muda:** o que cada elemento amostra; a resolução de handles, views e samplers; os pipelines sem tabela;
compute; OpenGL; o caminho de descriptor buffer.

**Revisões e testes:** `TRANSLATION_REVISION` e o `CACHE_VERSION_BASE` do Vulkan sobem, `fingerprint.sh write` no
mesmo commit. A decisão "reaproveita o set" sai como função pura testada com mutações (carimbo, geração, tamanho);
caso de tradução com limite 0, 1 e N conferindo set e binding de cada descritor; `native-shader-harness` e
`fingerprint.sh check`. Política L4 `table_descriptor_sets = split | single` enquanto o A/B não é feito.

**Medida e aceite (Windows):** FE na praça, `split` contra `single`: `sets kept`/`rewritten`, KB copiados e guardados
por draw, ocupação do worker, FPS e cauda; imagem igual nos quatro jogos (as tabelas são de materiais e de luzes).
**O que derrubaria:** driver que custe mais para ligar vários sets do que para reescrever um; imagem diferente.

## 13. Esperas de GPU por origem (GW)

Medida só de estatística, `entregue`: a linha `GPU waits off the back thread by origin` (nível completo, grupo `held`,
depois de `Back thread waits`) separa as esperas de `Wait(tick)` fora da trás por origem (fence, apresentação, runtime
do cache de buffers, outras) e as threads do jogo em `WaitForSyncOperation` por núcleo. A especificação e o relato do
codador estão no registro, rótulos 13 e 13.1; a leitura dos perfis sem estatísticas, no rótulo 7.4.

## 14. MD: leituras de memória de macro sem o dreno (planejador, 2026-11-15; desenho próprio, em rascunho; a versão anterior está no registro)

Direção do usuário (2026-11-15): desenho próprio, sem seguir os forks; eles e os logs servem de leitura. A referência
(Fritchii `v5.8.4`, `FrontDmaRead`) descreve o mesmo problema ("the front and the back took turns") e não é copiada:
lá a frente consulta caches com a trás rodando, o que aqui não se faz (`AGENTS.md` 4).

**Problema (verificado no código, medido em 7.5):** a macro nativa lê memória por FIFO DMA e a frente faz
`split.Drain` antes de **cada** leitura (`Maxwell3D::FrontRunMacro`, `memory_read`): ~1.250 por quadro no Ocarina. O
valor exato de uma leitura é o da memória do jogo depois de (a) tudo o que foi mandado antes ter rodado na trás e
(b) os caches terem descarregado o que guardam da faixa.

**Mecanismo (rascunho de desenho para o revisor; classe contrato: split e comandos).** Só a frente decide, com dados
dela e com dois números que a trás já publica sem trava (`consumed` do anel e a geração do mapeamento).
1. **Posição:** cada entrada mandada tem posição (`GpuSplit::CommandCapturePosition`).
2. **Escritas anotadas, com faixa em endereço de dispositivo:** palavra de upload de uniforme (com o valor) e report
   (16 bytes no endereço do report). **Escritor sem faixa:** qualquer outra entrada que a tabela de 14.2 classifique
   como escrevendo memória do jogo ou fazendo um cache descarregar nela (outros motores, upload inline, chamadas
   adiadas), mais dispatch de compute. Mudança de mapeamento (`MemoryManager::CommandMapGeneration` diferente da que
   a foto guardou) e espera de nível de host (`wait_for_idle`, entrada de lista com bit de sync) derrubam todas as
   fotos.
3. **Foto por página de dispositivo:** numa leitura que drena, a frente (com a trás parada, como hoje) descarrega as
   páginas inteiras lidas, buffers e reports pendentes, lê, e guarda a página com a posição e a geração do
   mapeamento. Tabela pequena de tamanho fixo; sem lugar, não guarda.
4. **Leitura seguinte, na ordem:** página sem foto, geração diferente, escritor sem faixa ou dispatch desde a foto,
   ou escrita anotada sobre as palavras lidas que não seja upload cobrindo todas: caminho de hoje (dreno, descarga,
   foto nova). Todas as palavras cobertas por uploads anotados desde a foto: o valor vem dos uploads. Nada disso: lê a
   memória do jogo direto (`ReadBlockUnsafe`), sem dreno.
5. **Draws não derrubam a foto.** Argumento: no hardware a macro lê quando o processador de comandos passa por ela,
   sem esperar o pipeline dos draws anteriores; o que um shader escreve só é garantido à macro depois de uma espera
   de nível de host, e essa derruba as fotos (item 2). O dreno de hoje entrega à macro dado mais novo do que o
   hardware garante. **É hipótese sobre o hardware**: fica dita aqui para o revisor e o usuário decidirem; a
   conferência do item 6 mede o caso em jogo.
6. **Política L4** `macro_memory_reads = drain | verify | snapshot`, experimento declarado com padrão `drain` (nada
   muda). `verify`: decide como `snapshot`, mas no acerto também drena, descarrega e relê, usa as palavras drenadas
   (o jogo se comporta como em `drain`) e conta quantos acertos teriam dado palavras diferentes, com linha de log
   limitada. `snapshot`: o mecanismo. Linha de estatística com leituras, acertos, encaminhadas e faltas por razão.

**Classes de entrada, fechadas com a tabela de 14.2 (planejador, 2026-11-15):**
- **Escrita anotada com faixa:** palavra de upload de uniforme (com o valor; encaminhável); report do 3D (16 bytes);
  semáforo do puller que escreve (`ProcessSemaphoreTriggerMethod` com `WriteLong` e `ProcessSemaphoreRelease`: 4 ou
  16 bytes no endereço do semáforo, que a frente tem nos registradores do puller).
- **Escritor sem faixa (derruba todas as fotos):** entrada para motor que não é o 3D nem o compute; `launch_dma` e
  `inline_data` do 3D; o `upload_state.FlushPartial` adiado do compute; mudança da geração do mapeamento; espera de
  nível de host (`wait_for_idle` do 3D e do puller, `NoteListCut`).
- **Dispatch (derruba todas as fotos, nesta etapa):** entrada para o motor de compute.
- **Não derruba:** draws (item 5) e as chamadas adiadas que só fazem cache descarregar (`FlushRegion`, fim de lista,
  fences: acquire, increment, `RefCnt`). Argumento: a foto descarregou as páginas inteiras; dado de GPU novo nelas só
  nasce de dispatch (derruba), de report (anotado byte a byte) ou de draw (item 5), e descarregar não cria dado novo.
- Só o motor 3D lê memória em macro (`KeplerCompute` não tem leitura); as fotos são do estado da frente do 3D.

**Donos, threads, lifetime, erro.** Todo o estado é da frente (posições, tabela de escritas, fotos), nasce e morre com
o estado da frente do motor 3D e é limpo quando o split para. A frente não consulta cache nem scheduler fora da
leitura que drena. Leitura fora de faixa mapeada: como hoje (falha da macro). W1 e P0 não são tocados.

**O que não muda:** o que uma leitura drenada devolve; as outras razões de dreno (acquire, fence, lista); os caches.

**Testes:** o núcleo de decisão é o cabeçalho puro de 14.1, estendido (mutações: ordem das razões, foto não refeita,
encaminhar com palavra descoberta, geração ignorada, espera de host ignorada); caso de sequência com oráculo "o que a
leitura sem dreno devolve é o que a drenada devolveria" num modelo de memória com uploads, reports e dispatch.

**Medida e aceite (Windows):** Ocarina na sacada com `verify`: zero palavras diferentes e a taxa de acerto; depois
`snapshot` contra `drain`: FPS, cauda, drenos de `macro memory` por segundo, imagem (oclusão por objeto: objetos que
somem ou piscam seriam o sintoma). Os outros três jogos com `verify`. **O que derrubaria:** diferença no `verify`;
objeto piscando com `snapshot`; taxa de acerto baixa.

**O que os logs guardados da referência mostram (medido por ela; `logs/2026-11-12-noite-23e3908/anexo-fritchii-v5.8.4-gpu-profile.txt.gz`,
Ocarina na vista da cabana, 41 a 42 FPS, ~1.780 draws por quadro):** 1,03 milhão de leituras de macro sem dreno contra
105 mil drenadas (91% sem dreno; faltas: 74 mil por compute ou cópia, 17 mil por escrita anotada, 13 mil sem faixa);
a frente dela espera a trás em leitura de macro 3,2 mil vezes/s (136 ms/s), contra 22,9 mil/s e 322 ms/s aqui. A
trás dela fica ~85 a 90% ocupada (846 ms/s de trabalho), isto é, o quadro de 24 ms é quase só a trás: frente e trás
trabalham juntas. Por draw, tudo somado, a trás dela gasta ~11,5 µs; a nossa, sem estatísticas, ~10 µs na sacada. **A
diferença contra a referência não é mais o custo por draw: é a sobreposição.** Se MD levar o quadro do Ocarina a
perto do trabalho da trás (~32 ms na sacada com `cut`), são ~30 FPS no lugar de 20 (teto, hipótese).

A especificação da simulação MD-0 está no registro, rótulo 14.1.

O relato da simulação MD-0, com a tabela de chamadas adiadas e a lista de métodos 3D classificados (primeira versão
de ED), está no registro, rótulo 14.2; a especificação dela, no rótulo 14.1.

### 14.4 Fotos sem a geração global, e `snapshot` como padrão (planejador, 2026-11-16; desenho fechado)

**Problema (medido, 15):** das ~2 mil leituras/s que ainda drenam no Ocarina, ~1,4 mil são "map generation". A geração
é um contador global: `MemoryManager::Map`, `MapSparse` e `Unmap` (só os três; `memory_manager.cpp`) sobem 2 por
mudança, chamados pelos ioctls de `nvhost_as_gpu.cpp` (levantamento de 2026-11-16, verificado). Qual ioctl dá ~700
mudanças/s é hipótese (`NativeRemap` por entrada).

**Fato que resolve (verificado em `macro_read_sim.h` `Tracker` e `macro_read_md.h` `AnswerRead`):** a foto é uma marca
de validade por página de **dispositivo** ("a memória do jogo desta página está em dia com a GPU até a posição P"), e
o acerto lê a memória na hora (`ReadUnsafe`). O mapeamento só entra na tradução do endereço da GPU para a página de
dispositivo, e as escritas anotadas já são guardadas por endereço de dispositivo. Mudar o mapa não muda o conteúdo de
página nenhuma.

**Mecanismo:** a foto deixa de guardar a geração e passa a guardar só o id do gerenciador (um canal continua sem
valer para outro). O memo de tradução de `Mechanism::DeviceAt` continua com a geração inteira, lida antes da
caminhada (o protocolo de `map_generation.h`): geração nova custa uma caminhada da tabela, não um dreno. Leitura cuja
página da GPU passou a apontar para outra página de dispositivo cai na foto dessa outra (ou em "no snapshot").

**O que fica relaxado (hipótese declarada):** escrita anotada pelo mapa de quando foi mandada e executada pela trás
depois de um remapeamento do mesmo endereço cairia noutra página sem a frente saber. A geração global cobria isso por
acaso. Não é exposição nova: a trás traduz na execução **tudo** o que desenha, então um jogo que remapeia sob comando
em voo já quebra vértice, textura e uniforme. **Derrubaria:** diferença no `verify`.

**Padrão:** `macro_memory_reads=snapshot` passa a ser o padrão no `dev` (evidência: `verify` com 0 palavra diferente
em 21 mil leituras/s no Ocarina, 15; decisão do usuário de 2026-11-16 em `plan.md`). `drain` e `verify` continuam
selecionáveis. Devido antes do `main`: `verify` nos outros três jogos e o A/B. **Voltaria a `drain`:** objeto
piscando ou sumindo, diferença no `verify` em qualquer jogo.

**Testes:** foto sobrevive a uma mudança de geração que não mexe na tradução (acerto); tradução mudada lê a foto da
página nova, nunca a da antiga; memo sem a geração (mutação) entrega tradução velha e o teste cai; o oráculo aleatório
de `macro_read_md.cpp` com remapeamentos continua sem diferença.

## 20. Fila depois da rodada dos tetos (planejador, 2026-11-16)

O que 19 mudou: a ordem passa a ser guiada pelo piso de 27,8 ms e pelas esperas síncronas da placa, não pelo custo
do draw na trás. Os rótulos 16, 17 e 18 foram para o registro.

### 20.1 ID: invalidação quieta sem as travas (desenho fechado em 2026-11-16; classe contrato; revisão em lote)

**Problema (medido, 19):** 60 mil lotes/s de `FlushCaching` e 177 mil invalidações/s de upload inline pegam
`texture_cache.mutex` e `buffer_cache.mutex` e não mudam nada.

**Mecanismo:** um mapa de bits atômico, 1 bit por página de dispositivo, "invalidar esta página não faz nada".
`RasterizerVulkan::InnerInvalidation` e a invalidação de `AccelerateInlineToMemory` consultam o mapa antes das
travas; todas as páginas com o bit: voltam sem travar. Senão, o caminho de hoje, e no fim ligam o bit das páginas
que a classificação de ID-0 (já sob as travas) deu como quietas. **Todo ponto que arma uma página desliga o bit
antes de ler a memória do jogo para a cópia do cache:** registro de buffer, sincronização que limpa a marca de CPU,
marca de escrita da GPU, registro e rastreio de imagem, registro de shader, registro de query. Escrita do jogo só
deixa a página mais quieta.

**Ordem que garante (a conferir na revisão):** quem escreve a memória e depois lê o bit, contra quem desliga o bit
e depois lê a memória: pelo menos um vê o outro. **Conferência:** com estatísticas completas, o atalho também roda
a classificação sob as travas e conta divergência. **Risco:** ponto de armar esquecido é dado velho em silêncio; a
lista sai das quatro consultas de ID-0, e a conferência é o que a prova em jogo.

**Ganho esperado:** ~3,5 ms por quadro de CPU da trás e 240 mil aquisições de trava por segundo a menos, que as
threads do jogo também disputam. A trás ocupada é caminho crítico (21), então conta em quadro (hipótese até medir).

### 20.4 Relato: ID e `diag_skip` sem a apresentação de CPU (codador, 2026-11-16; `95a4012f..HEAD`)

```text
Item: ID (20.1) e diag_skip (21). Commits: `95a4012f..HEAD` (11 de código e teste, 1 de docs). Relato: `draw-path-plan.md` 20.4.
Harnesses: frame-stats 206 casos/140.428 asserções (O2, ASan, TSan); policy 84 casos; memory-tracker 39; back-stats 26, 1 falha de base (PrepareCounter).
Mutações: quiet-pages 18, tracker 7, policy 10, draw-shortcuts 9, derrubadas; controle 0.
msvc-check: 21 file(s): 21 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: vk_rasterizer.cpp, present/layer.cpp, back_thread_stats.cpp, shader_cache.cpp, templates de buffer_cache.h, texture_cache.h e query_cache.h.
Só o Windows confirma: `self-check disagreements 0` com EDEN_BACK_THREAD_STATS=3; imagem igual com `quiet_invalidations=off`; FPS e `Cache locks` contra `off`; `diag_skip=draws` sem `composite`.
Custo esperado: FlushCaching e upload inline em todos os jogos: duas travas viram bits e uma cerca; cada ponto que arma, um incremento atômico e uma limpeza, sob travas já tomadas; medida falta.
Lacunas locais decididas: PageRange no rasterizador; `Arming` em lote no tracker; ganchos de teste em SetBatch/Arm.
Parei por: fim da entrega.
```

**Pontos que armam** (epoch++, depois limpa; na seção crítica da mudança, antes de o cache ler a memória):
- `word_manager.h` `ChangeRegionState` (CPU desligado, CachedCPU) e `ForEachModifiedRange` (clear de CPU/CachedCPU), sob `buffer_cache.mutex`; em produção só `ForEachUploadRange` (`SynchronizeBuffer`, trás).
- `buffer_cache.h` `MarkWrittenBuffer` e `DMACopy` (faixas GPU-modificadas): trás, mesma trava.
- `texture_cache.h` `RefreshContents`, `JoinImages`, `PrepareImage(invalidate)` (antes de limpar `CpuModified`) e `RegisterImage`: trás e apresentação, sob `texture_cache.mutex`.
- `shader_cache.cpp` `Register`: quem monta o shader, sob `invalidation_mutex`. `query_cache.h` `CounterReport`: sob `cache_mutex`.

**Desvios:** a classificação roda **antes** da passagem de hoje, sobre páginas inteiras. `ClassifyWrite` não pede mais registro (`WriteMemory` marca o tracker e subtrai faixas GPU também sem buffer). Fora das quatro consultas: `InvalidateRegions` dos shaders roda `RemovePendingShaders` para entradas só marcadas por `OnCacheInvalidation` (`SyncGuestHost` não tem chamador), então o leitor também exige `!HasPendingRemovals()`; `DropRejections` não entra (`ThrowIfRejected` confere o hash). `AllQuiet` faz `atomic_thread_fence(seq_cst)`: a escrita no guest não é atômica e no x86 se reordena com a leitura do bit. O shader arma em `Register`, a janela de hoje (a leitura do código vem antes). Mudança entre classificação e nova pergunta aos bits é `raced`, não divergência.

**Linha** (fim de `Quiet invalidations (ID-0)`): `; quiet bits (draw-path-plan 20.1): called quiet by the bits, flush caching {n}/s, inline {n}/s; bits set {n}/s, cleared by arming {n}/s, epoch conflicts {n}/s; self-check disagreements {d} (must be 0), raced with an arming {r}` (`: off` com a política desligada). Bits postos em `InnerInvalidation` e `AccelerateInlineToMemory`.

**Dúvida:** o risco é estado fora das quatro consultas (como as pendências de shader). `diag_skip`: sem `UpdateRawImage` a imagem crua nunca recebe layout (só diagnóstico).

## 22. Invalidação quieta medida e os tetos sem o artefato (planejador, 2026-11-16; `dev` `6d70cdc4`; `logs/2026-11-16-quietas-6d70cdc/`; uma partida de cada)

| Ocarina, sacada, nível 1, por quadro | normal `091353` | `diag_skip=draws` `091719` | `=draws-dispatches` `091532` |
| --- | --- | --- | --- |
| quadro (CSV) | 45,1 ms (22,2 FPS) | 29,1 ms (34,3) | 19,5 ms (51,2) |
| trás ocupada | 31,2 ms | 15,4 ms | 11,4 ms |
| outras threads esperando a placa | 13,4 ms | 10,1 ms | 2,8 ms |
| frente esperando o jogo | 0 | 0 | 0,5 ms |
| `composite` | 0,2 ms | 0,1 ms | 0,04 ms |

- **ID (20.1, 20.4):** `091203`, nível completo: os bits respondem 100% dos 58,5 mil lotes/s de `FlushCaching` e 169
  de 173 mil invalidações/s de upload inline; **0 divergências, 0 corridas**; `Draw shortcuts` 0 diferenças. Entre
  os builds `8294e9bd` e `6d70cdc4`, no nível 1: trás ocupada 33,9 → 31,2 ms, quadro 47,3 → 45,1 ms, upload inline
  6,2% → 2,2% da parede (uma partida de cada; o A/B no mesmo build não é conclusivo: só há duas capturas sem
  estatísticas, 22 e 23 FPS, e uma delas é a primeira partida do build).
- **O `diag_skip` corrigido funciona:** `composite` voltou a ~0. Os tetos de 21 estavam 8 a 10 ms piores do que o real.
- **A conta fecha:** trás ocupada mais esperas da placa dá 44,6 de 45,1 ms.
- **Ruído entre sessões:** no mesmo ponto, sem estatísticas, as capturas de hoje foram de 22 a 27 FPS. Comparação
  entre partidas só vale pelo CSV, com o mesmo nível de estatísticas, alternando.

**O quadro normal, por parcela (nível 1):**

| Parcela | ms | Como se vê |
| --- | --- | --- |
| preparo de draw na trás | 17,3 | span `prepare draw` 38,4% |
| entradas do anel fora de draw, clear, compute e upload (escritas de registrador e o que elas disparam) | 10,0 | `other busy` 22,2%; sem draws nem dispatches ainda são 10,3 ms |
| compute, upload inline, clear | 3,4 | 4,3% + 2,2% + 1,1% |
| esperas da placa ligadas aos dispatches | ~7,3 | 10,1 → 2,8 ms ao tirar os dispatches |
| esperas da placa ligadas aos draws | ~3,3 | 13,4 → 10,1 ms ao tirar os draws |
| outras esperas da placa | 2,8 | o que sobra sem draws nem dispatches |

**O que isso muda na ordem:** as esperas da placa (13,4 ms) e as escritas de registrador (10 ms) passam à frente
dos cortes no draw: são maiores do que eu supunha e nenhuma das duas tem desenho. Primeiro o levantamento das
esperas (o que cada uma entrega e quem a pede), depois o desenho.

## 23. As esperas da placa e as escritas de registrador, por dentro (planejador, 2026-11-16; levantamento por subagente sobre `6ce84b5e` e os logs de 22; conferido por amostragem; tabelas completas no relato, não guardadas)

**Esperas (corrige 22):** das 13,4 ms por quadro de "outras threads esperando a placa", ~10,6 são a
`GPUFencingThread`, uma thread auxiliar; só parte disso segura alguém. O que **segura a frente com a trás parada**:

| Espera | Por quadro | O que entrega | Grau |
| --- | --- | --- | --- |
| `Scheduler::Finish` na leitura de lista escrita pela GPU (`DmaPusher::ProcessGpuWrittenEntry` → `RasterizerVulkan::ReadGpuWrittenList` → `DownloadBufferMemory`) | 8,1 vezes, 2,8 ms | ~58 bytes de argumentos de draw por espera; cada `Finish` submete e espera **tudo** o que foi gravado até ali | medido |
| acquire nativo forçado (`ForceFencesForAcquire`, `native_acquire_fences=force`) | ~4,6 vezes, 4 a 5 ms | 13 MB/s de downloads de buffer que o jogo lê e as queries; nunca satisfaz o próprio acquire | medido no nível completo; hipótese no nível 1 |

A soma "trás ocupada + esperas = quadro" de 21 e 22 fecha em parte por coincidência: a trás fica parada 14 ms por
quadro, dos quais ~7 a 8,5 são essas duas esperas e o resto é a frente trabalhando sozinha. A referência (Fritchii)
copia a página da lista logo depois do dispatch que a escreve e espera só o tick dessa cópia, não um `Finish`.

**Escritas de registrador (nível completo, que infla o custo por entrada):** 2,28 milhões de entradas/s de 3D fora
do que disparam, 63 ns cada, 8,4 ms por quadro. As maiores: report por draw (`report_semaphore.query`, 45 mil/s a
628 ns: monta um `std::function`, pega `cache_mutex`); palavras de uniforme (`const_buffer.buffer`, 319 mil/s a
~73 ns, cada uma com tradução de endereço e entrada no acumulador de invalidação); `render_enable.mode` (43 mil/s a
338 ns, chama `FlushCaching`); `draw.begin` (253 mil/s, 99% repetindo o valor); endereço e tamanho do uniforme (398
mil/s a ~34 ns, armazenamento puro). Toda escrita de macro passa por chamada virtual, shadow, três tabelas de
flags e dois `switch`, mesmo quando o método não executa nada; as escritas fora de macro já têm um caminho curto
(`method_sink`).

**Itens que saem daqui:**

| Item | Ideia | Teto por quadro (hipótese) |
| --- | --- | --- |
| RR1 | escritas de registrador 1: escrita de macro que não executa nada pelo caminho curto que a de fora de macro já usa; palavra de uniforme com a tradução guardada e sem acumular invalidação de página quieta; report sem alocação | ~3 ms |
| LW | leitura de lista sem `Finish`: a trás copia as páginas de lista conhecidas logo depois do dispatch que as escreve, a frente espera só esse tick (porte próprio do Fritchii; mexe no consumidor `cut` de `gpu-produced-data-plan.md`) | ~2,5 ms |
| AW | acquire forçado: saber o que os 13 MB/s de downloads são e se dá para esperar só o tick deles | até ~4 ms; sem desenho |

**Tamanho do problema:** sem draws e sem dispatches o quadro ainda tem 19,5 ms (22). Os cortes listados aqui e em
20 somam uns 8 a 10 ms de 45. Para passar muito de 30 FPS nesta cena o preparo de draw (17 ms) precisa da reescrita
em paralelo; 60 FPS aqui não sai de uma lista de cortes.

### 23.1 Relato: RR1, três cortes nas escritas de registrador (codador, 2026-11-16; `cf394818..abf2feb6`)

```text
Item: RR1. Commits: `cf394818..abf2feb6` (6 de código e teste, 1 de docs). Relato: `draw-path-plan.md` 23.1.
Harnesses: frame-stats 211 casos/140.498 asserções (O2, TSan, ASan); policy 87 casos (O2, ASan); cq-harness 6 binários, `front_method_class` 2 casos; back-stats 26, 1 falha de base (PrepareCounter).
Mutações: ring-shortcuts 29 de 29 derrubadas (2 equivalentes fora da lista); policy 4 de 4; controles 0. Mutação do teste congelado de máscara: derrubada.
msvc-check: 18 file(s): 18 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: gpu_split.cpp, maxwell_3d.cpp, memory_manager.cpp, vk_rasterizer.cpp, back_thread_stats.cpp, query_cache.h (instanciado e conferido pelo msvc-check em vk_query_cache.cpp).
Só o Windows confirma: `self-check disagreements 0` com EDEN_BACK_THREAD_STATS=3; imagem e uniformes iguais a `off`; FPS e `Ring shortcuts` contra `off`.
Custo esperado: menos trabalho por escrita de macro e de uniforme; extra por palavra de uniforme: leitura de geração, um virtual e `AllQuiet`; medida falta.
Lacunas locais decididas: memo guarda o endereço de dispositivo, não o ponteiro; virtual `QuietCommandWrite` no rasterizador.
Parei por: fim da entrega.
```

- **Item 1, equivalência:** `Maxwell3D::CallMethod` abaixo de `0xE00` (`NUM_REGS`) = `ProcessShadowRam` + `ProcessDirtyRegisters` + `ProcessMethodCall`; `ConsumeSinkImpl` faz os dois primeiros por modo (Track e TrackWithFilter gravam a sombra, Replay lê, o resto passa o valor) e `shadow_ram_control` é executável, logo não muda no meio. Os rótulos de `ProcessMethodCall` e de `DrawManager::ProcessMethodCall` estão todos em `IsMethodExecutable` (`front_method_class.cpp`, cópia congelada); `topology_override` é executável sem rótulo. Contadores D3 e `MacroWriteScope` ficam (mesma função e mesmo escopo). Nenhum rótulo toca `native_execution_failed`: a escrita não falha, e `ClearNativeFailures` já não rodava em escrita de macro. Só o 3D (a frente marca; a trás confere a máscara e `method < NUM_REGS`). Aplicada na hora, não no `method_sink`: o sink é consumido antes (ordem) e o D3 mantém a origem de macro. Única diferença: o `ASSERT(executing_macro)` de CallMethod (depuração; a trás tem 0 com macros na frente).
- **Item 2:** `WriteBlockCached` por chamada: `WriteBlockImpl` sem invalidar (ponteiro de `GetPointer` e `memcpy`; página grande não contínua usa `WriteBlockUnsafe`; página sem mapa é pulada), `accumulator.Add`, e com `Probes(held, full)` as marcas `flush_origins` e `NoteAddition`. Mantidos: o `NoteUnifiedMemoryWrite` (fica em `ProcessCBMultiData`) e as marcas ao acumular; ao pular, nada é marcado (marca sem lote sujaria o próximo). Threads: costura em `CallMultiMethod`, `CallMethod` e o HLE `ClearConstBuffer`, sempre na thread que aplica comandos (trás com o split, GPU sem); a frente roda só `FrontWrite`. Escrita que cruza página, página sem host ou sem mapa: o caminho de antes. Hipótese: pular na escrita e não no flush é equivalente (ordem de 20.1).
- **Item 3, achado (leitura, sem medida):** por report: `std::function` de captura ~80 bytes (aloca em qualquer biblioteca), `GpuToCpuAddress`, dois `GetPointer`, `cache_mutex` com `Arm` (época e limpa) e `insert_or_assign` num mapa de mapas (alocação do nó), fila de `std::deque<std::function>` do gerenciador de cercas e depois a execução sob `cache_mutex`. Feito: captura de 56 bytes (`static_assert`), que a MSVC guarda sem alocar (hipótese: a biblioteca não está na nuvem); com libstdc++ ainda aloca. Não feito (muda dono ou ordem): o mapa de consultas registradas e o tipo da fila.
- **Linha:** `Ring shortcuts (draw-path-plan 23): macro writes to methods that execute nothing, short path {n}/s, full path {n}/s; constant buffer words, short write {n}/s (translation memo hit {p}%, left out of the accumulator {p}%), path of before {n}/s; self-check of the left out: {k} classified, disagreements {d} (must be 0), raced with an arming {r}; reports with the compact capture {n}/s` (`: off` com a política desligada).

## 24. A reescrita: o draw em paralelo (planejador, 2026-11-16; decisão do usuário: "pode partir pra reescrita"; desenho de contrato, revisão em lote)

**Por quê (22, 23):** o quadro do Ocarina é a trás ocupada (31 ms) mais as esperas que param a frente (7 a 8 ms).
Na trás, 17 ms são preparo de draw e 10 ms são escritas de registrador, as duas numa thread só, sem ponto quente.
Lista de cortes não chega: sem draw e sem dispatch o quadro ainda tem 19,5 ms. O que muda a conta é a trás deixar
de ser uma fila de uma thread.

**Forma final (os princípios de 3.4):** a frente já é a dona dos registradores (`FrontState`) e roda as macros. O
que sai dela passa a ser **dado**, não chamada: blocos de estado e, por draw, um pacote imutável. A trás vira dois
trabalhos que não se tocam, cada um com o seu cache e a sua trava: o lado das **texturas** (handles, views, alvos,
descritores de imagem) e o lado dos **buffers** (storage, vértice, índice, uniformes). Eles só se encontram na
gravação, que continua em ordem.

**Etapas, cada uma mensurável sozinha e desligável por política:**

| # | Etapa | O que muda | Teto na trás (hipótese) |
| --- | --- | --- | --- |
| PD-0 | medida: o draw de hoje já se divide? | cada lado marca a thread com o lado em que está; toda entrada do outro cache, do scheduler e da fila de descritores conta por sítio. Só estatística | 0; decide PD-1 |
| PD-1 | os dois lados em paralelo dentro do draw | uma thread auxiliar faz o lado das texturas enquanto a trás faz o dos buffers; faixas de descritores pré-calculadas por pipeline; gravações de cada lado em lista própria, juntadas em ordem fixa antes do registro do draw; draw com dependência cruzada roda em série e conta o motivo | ~5 a 6 ms |
| ST-1 | estado como dado | a frente manda as escritas de registrador que não executam nada em blocos; a trás aplica num laço (valor, shadow, flags), sem chamada por escrita. RR1 item 1 é o primeiro degrau | ~4 a 6 ms |
| LW | lista da GPU sem `Finish` (23) | cópia logo depois do dispatch, espera só do tick dela | ~2,5 ms de espera |
| PD-2 | pacote de draw e segunda thread de recursos | o draw para de ler `maxwell3d->regs` na resolução: lê o pacote. Só depois de PD-1 e ST-1 medidos | a decidir |

**Contrato de PD-1 (o que não pode ser violado):**
- Cada lado só entra no próprio cache e só pega a própria trava. Os registradores são só leitura durante o draw
  (a trás não aplica entradas enquanto prepara).
- Nenhum lado grava no scheduler nem na fila de descritores compartilhada: grava na lista e na faixa dele. A junta
  é um ponto só, na trás, em ordem fixa (texturas, depois buffers), antes de `ConfigureDraw`.
- A thread auxiliar é da trás: nasce e morre com ela, não tem fila própria, só o draw corrente; a trás espera por
  ela girando. Nada de trava nova: o repasse é um par de atômicos.
- O que cruza os lados não é paralelizado: buffer de textura, barreira depois de cópia, laço de realimentação,
  mudança de reescala, qualquer coisa que PD-0 contar. Esses draws seguem pelo caminho de hoje, contados por motivo.
- Política `draw_sides = serial | parallel` (padrão `serial` até PD-0 dar zero cruzamento nos quatro jogos).

**O que derrubaria:** PD-0 mostrar cruzamento na maioria dos draws; o repasse custar mais do que o lado menor
(~2 µs por draw); a máquina sem núcleo livre (hoje 6,1 de 8 ocupados, um deles o jogo girando em espera).

**Expectativa, dita antes de medir:** trás de 31 para ~19 a 21 ms com PD-1 e ST-1; com LW, quadro perto de 28 a
30 ms no nível 1 (hipótese). É ~35 FPS, não 60. PD-2 é o que vem depois, se os números pedirem.

### 24.1 O que os recomps do mesmo jogo fazem (levantamento de leitura, 2026-11-16; Longshot `01d3ee79`, NX2navi `52569592`; relato de subagente, não conferido por mim)

Os dois recompilam o código do jogo e implementam a API NVN2 direto em Vulkan; não têm fluxo de comandos de GPU para
interpretar, então o custo de registrador que temos (23) não existe neles. O que serve aqui, como regra geral:

| Ideia deles | O que trocaria aqui | Onde entra |
| --- | --- | --- |
| argumento de draw escrito pela GPU fica na GPU: conversão na placa e `IndirectCount` | a leitura de volta das listas (8 esperas por quadro, item LW) | substitui o desenho de LW quando a lista só carrega contagens; pede leitura de `gpu-produced-data-plan.md` |
| passada só de estado, foto a cada N draws, e segmentos de ~160 draws gravados em paralelo | a fila de uma thread da trás | é a forma de PD-2; confirma a ordem PD-1 → PD-2 |
| esperar só o valor da escrita de volta que a CPU vai ler; terminar a espera do jogo antes do trabalho de fim de quadro | o acquire forçado (item AW) | AW ganha desenho a partir disso |
| escrita da GPU fica no espelho; a CPU traz no primeiro toque, por falha de página | os 13 MB/s de downloads | UM-3 muda de forma (`unified-memory-plan.md`) |
| laço de espera detectado e cedendo o núcleo | o núcleo 0 girando 8 milhões de vezes por segundo | sem item: aqui seria no tradutor de CPU |

**O que derruba uma hipótese nossa:** leitura direta da memória importada foi lenta nos dois (voltaram a espelhos):
UM-2 como "ligar direto" perde prioridade; H2 de `unified-memory-plan.md` fica como provavelmente falsa.

### 24.2 Relato: PD-0 (codador, 2026-11-16; `07a17e13..HEAD`)

```text
Item: PD-0 (24), só estatística. Commits: `68f9b254`, `0837acd7`, `dd00d250`, `1d728d8b` + este (docs).
Harnesses: frame-stats 222 casos (O2, TSan, ASan; 11 novos `[draw-sides]`); back-stats 26 casos, 1 falha de base (PrepareCounter).
Mutações: 27 derrubadas, controle 0. msvc-check: 14 arquivos, 0 achados, 1 `not checked` (device_memory_manager.inc).
Não compilou na nuvem: vk_graphics_pipeline.cpp, vk_compute_pipeline.cpp, vk_scheduler.*, vk_update_descriptor.*, vk_staging_buffer_pool.cpp, buffer_cache.h e texture_cache.h, back_thread_stats.cpp, memory_manager.cpp.
Só o Windows confirma: a linha com `EDEN_BACK_THREAD_STATS=3` (ou `perf`) nos quatro jogos. Interferência: um carimbo por troca de lado (~12 por draw) e uma carga por sonda.
Parei por: fim da entrega.
```

- **Lados de `ConfigureImpl`** (T texturas, B buffers, M misto, N nenhum; spans de `Mark` não servem: `Setup` e `PostConfigure` misturam, o tempo é um carimbo por troca): T = `SynchronizeDescriptors`, handles e tabelas, samplers e bancos, `FillImageViews`, `PushImageDescriptors`, `UpdateRenderTargets`, `CheckFeedbackLoop`. B = `SetUniformBuffersState`, binds de storage, `UnbindGraphicsTextureBuffers`, xfb + `UpdateGraphicsBuffers` + `BindHostGeometryBuffers`, `BindHostStageBuffers`. M = `add_buffer` (view do cache de texturas + `BindGraphicsTextureBuffer`), `Acquire` da fila, `PostCopyBarrier`. N = VPRS, hashes de estatística, `render_area`; fora de `ConfigureImpl`: chave, `ConfigureDraw`, estados, queries, draw. Compute igual (`Configure`).
- **Cruzamentos por construção:** os três M; `BufferCache::DownloadMemory` na tabela de handles (T entra em B); flags sujas num `std::bitset<256>` só (todos os índices < 64: RMW da mesma palavra); pool de staging dos dois caches.
- **Sondas:** entradas dos dois caches, `Scheduler` (Record, RequestRenderpass, RequestOutside..., Flush, Finish, InvalidateState), `Add*` e `Acquire` da fila, leituras do `MemoryManager` e do `DeviceMemoryManager`, `StagingBufferPool`; escritas: flags (`Dirty*`, 15 pontos), cache de handles do pipeline (3, só anotadas: só a textura lê).
- **Linha:** `Draw sides (PD-0, draw-path-plan 24): draws {n}/s, splittable {p}%; not splittable by the first reason: {6 motivos} {n}/s; splittable if the descriptor interleave is set aside {p}%; per draw: texture side {t} us, buffer side {b} us, mixed {m} us, neither {x} us; scheduler records texture {a} buffer {b}; other scheduler calls ...; descriptor entries ...; guest memory reads ...; top crossing sites: {sítio} {n}/s, ...; compute: no dispatches | dispatches {n}/s, splittable {p}%; ...` (grupo `perf`, completo).
- **Não sondado:** getters inline (`BankGeneration`, `ViewGeneration`, `TakeVirtualRangeCounts`, `any_buffer_uploaded`); leitura por `GetPointer` (só `read_handle_word` conta); `runtime.*` dos caches fora do scheduler e do pool.
