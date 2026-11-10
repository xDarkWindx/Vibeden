# Registro dos achados 7.5, 7.7, 7.8 e 7.9 (seções movidas de `gpu-contract-inventory.md`)

Seções datadas que saíram de `docs/gpu-contract-inventory.md` na consolidação de 2026-11-09, **sem mudança de texto e com os
mesmos números**: rascunhos, investigações, revisões e deltas que um desenho fechado, um relato ou um parecer posterior já
substituíram. Uma citação antiga a `gpu-contract-inventory.md` 7.5.1 a 7.5.14, 7.5.16, 7.7.1 a 7.7.3, 7.7.5 a 7.7.10, 7.8.1,
7.8.2, 7.8.4, 7.9 (rascunho), 7.9.1, 7.9.4, 7.9.5 ou 7.9.9 F1 a F9, D1 e D2 (primeira versão do 7.9.9, movida em 2026-11-10) ou ao rascunho 7.9.9 em etapas (segunda versão, a que o parecer 7.9.10 leu em `3b1f8ea`, movida no fechamento 7.9.11) vale aqui. O que vale hoje de cada achado está no próprio inventário, no
parágrafo "Estado consolidado" de cada um. Só consulta.

#### 7.5.1 Rascunho do desenho (planejador, 2026-11-08, árvore `567944c`; classe contrato, rodada única)

**Fatos novos (verificado):**
- A submissão zera: `Scheduler::SubmitExecution` → `EndPendingOperations` → `CounterReset(ZPassPixelCount64)`
  (`vk_scheduler.cpp:388,469-471`). `ResetCounter` pausa, **abandona** a query corrente e agenda `amend_value =
  accumulation_value = 0` (`vk_query_cache.cpp:198-211`).
- O fim de render pass **já** pausa e retoma o mesmo contador sem zerar: `EndRenderPass` desliga o
  `ZPassPixelCount64` (`vk_scheduler.cpp:488`, `CounterEnable(..., false)`), e o recomeço reserva outro slot
  (`StartCounter`, `vk_query_cache.cpp:169-183`). Uma query que atravessa render passes vira várias fatias
  (`size_slots > 1`) somadas no `PresyncWrites` pelo prefix scan (`:298-344`). Ou seja, a soma de fatias num mesmo
  intervalo de contagem já existe e é usada; a submissão é o único ponto que joga a contagem fora.
- O reset pedido pelo jogo é outro caminho e continua sendo reset: `Maxwell3D::ProcessCounterReset`
  (`maxwell_3d.cpp:657`) → `RasterizerVulkan::ResetCounter` (`vk_rasterizer.cpp:853-865`) → `CounterReset`.
- Os bancos têm contagem de referências e só são liberados fechados e sem referências (`bank_base.h:44-64`).

**Contrato (invariante):** o valor reportado de uma query de amostras é a soma das amostras de todos os draws entre o
último reset **do jogo** e o report, independente de quantas submissões o emulador fez no meio
(`architecture-plan.md` 2.2). Nenhum limite de recurso pode descartar contagem em silêncio (AGENTS 5.1).

**Mecanismo proposto:**
1. Na submissão, fechar (pausar) o contador de amostras em vez de zerar: `EndPendingOperations` chama `CounterClose`
   para `ZPassPixelCount64`, como o `EndRenderPass` já faz na prática. O reset do jogo não muda.
2. **Não portar** a segunda parte do PR #121 do Lichii (reset por limite de `BANK_SIZE`, 7.5 acima): se existir um
   limite de recurso para uma query longa, ele dobra a soma parcial no acumulador (o mesmo caminho do
   `PresyncWrites`) e continua; nunca zera.
3. Lifetime: uma query aberta que atravessa submissões mantém referência a todos os bancos das suas fatias até ser
   resolvida; nenhum banco é reciclado enquanto a fatia não foi lida.

**O que o codador precisa confirmar no código antes do fechamento (perguntas abertas, cada uma com `arquivo:linha`):**
- (Q1) Uma query que hoje atravessa render passes já cobre bancos diferentes? Se sim, a mesma lógica cobre submissões;
  se não, qual é o limite e o que acontece nele.
- (Q2) O `PresyncWrites`/`SyncWrites` roda com query aberta? A fatia aberta entra na soma da próxima sincronização
  sem ser contada duas vezes (`ReplicateCurrentQueryIfNeeded`, `:345`)?
- (Q3) O `AbandonCurrentQuery` da submissão hoje evita algum problema de lifetime (banco ou buffer de resolução
  liberado entre submissões) que o fechamento passaria a expor?
- (Q4) Drivers com caminho especial (`:236-241`, Qualcomm/ARM/Turnip) continuam corretos.

**Testes:** o streamer depende do Vulkan e não compila na nuvem. Proposta: extrair a contabilidade de fatias e
acumulação (quando abrir slot, quando somar, quando zerar) numa lógica pura testável com um fake de pool de queries,
com os casos de 7.5 acima (submissão no meio; o mesmo trabalho em partições diferentes dá o mesmo valor; query longa
por vários bancos; reset do jogo; retomada depois de pausa). Se a extração ficar grande demais, o codador para e
reporta, e o teste vira diagnóstico no Windows.

**Validação no Windows:** build; `tests.exe`; um diagnóstico temporário (chave declarada, destino: remoção depois do
A/B) que conte, por sessão, queries de amostras que atravessaram submissão; A/B no FE (ponto de medida) e uma cena
do Bananza, por ser mudança de padrão (AGENTS 4), com imagem conferida.

**Quem desenha o resto:** a investigação de Q1–Q4 pede código; o codador fecha o rascunho depois do A3/A4, ou antes
se o revisor achar que as perguntas mudam o mecanismo.

#### 7.5.2 Revisão do rascunho 7.5.1 (revisor, 2026-11-08, árvore `cf79fcb`)

**Veredito: ajustar; investigar Q1–Q4 antes do fechamento.** A direção de trocar o reset de submissão por pausa
preserva a distinção correta entre fronteira do host e reset do guest. **Ainda não está demonstrado que só essa
substituição cumpre a invariante de 7.5.1.** As perguntas podem decidir representação, checkpoints, retenção e caminho
de resolução; não são detalhes locais a deixar para depois de codar. Esta é a rodada única do rascunho, não um
fechamento nem uma implementação. Todos os caminhos abaixo foram apenas lidos; nenhum resultado Vulkan foi medido.

**Todos os bloqueantes:**

- **[B] B1 — soma multibanco e recursos de query longa ainda não têm mecanismo fechado.** Q1 tem um “sim” parcial:
  `renderer_vulkan/vk_query_cache.cpp:451-497` liga bancos por `next_bank`, aumenta `size_banks/size_slots` e adiciona
  uma referência por slot; `ApplyBankOp` percorre essa cadeia (`:411-425`). Portanto 256 slots não são um limite
  lógico da query. Mas isso **não prova** a implicação “a mesma lógica cobre submissões” do rascunho:
  `ApplyBanksWideOp<true>` agrupa/ordena por **índice físico** em `std::map` (`:429-447`), as cópias concatenam nessa
  ordem (`:256-284`) e o endereço final usa o offset do banco inicial mais `size_slots-1` (`:306-312`).
  O pool recicla índices antigos (`query_cache/bank_base.h:80-91`); uma cadeia temporal de um banco 1 para um 0
  reciclado não tem a ordem numérica presumida. Para uma query que pega o último slot de 1 e o primeiro de 0,
  copiar 0 antes de 1 coloca o offset calculado depois das duas fatias, não no final lógico delas. É um
  contraexemplo de contabilidade permitido pelas estruturas, não um defeito observado em jogo.
  Além disso, o scan é particionado em **2048** somas (`vk_compute_pass.cpp:460-506`); o shader com subgroups
  compara checkpoints com índices locais em `host_shaders/queries_prefix_scan_sum.comp:88,94-110`, enquanto o
  sem subgroups usa `buffer_offset` e arrays de 2048 (`queries_prefix_scan_sum_nosubgroups.comp:49-57,70-83`).
  O codador precisa conferir ordem, offsets, checkpoints e limites dos dois caminhos, inclusive além de 2048;
  não basta testar dois bancos novos em ordem crescente.
  **Requisito para fechar:** definir como cada fatia entra uma vez e na ordem lógica em todo tamanho suportado,
  inclusive reciclagem, e qual é o limite/ação de recursos. Sem report pendente, `PresyncWrites` retorna (`:235`):
  não existe hoje um checkpoint automático nesse caminho para dobrar a parcial como promete o passo 2. Só manter
  todas as referências pode crescer até o reset/report/consumo apropriado; o custo e o gatilho de eventual redução
  precisam ser fechados, sem reset por limite. Não se escolhe aqui entre mecanismos que atendam à invariante.

- **[B] B2 — o checkpoint entre resoluções não está provado para os consumidores CPU e GPU.** Q2 pode mudar o
  mecanismo, não só a chamada na submissão. `query_cache/query_cache.h:363-374,465-467` chama Presync/Sync no WFI
  e ao comprometer flushes. No streamer, `WriteCounter` pausa e cria um **snapshot** do intervalo, mas conserva a
  query corrente (`vk_query_cache.cpp:345-369`); draws posteriores podem estendê-la antes do Presync.
  Presync copia somente os intervalos dos reports em `pending_sync` (`:256`), mas dimensiona/escaneia por
  `num_slots_used` (`:249-252,323-325`). Só **depois** replica a query corrente inteira, agenda amend e abandona a
  corrente (`:334-342,518-544`). Assim, na sequência `reset → draw A → report R1 → draw B → WFI`, B pode estar na
  corrente replicada sem estar nas faixas copiadas de R1. É necessário definir se B fica para depois ou entra no
  checkpoint agora, mantendo CPU e GPU coerentes, sem presumir equivalência por haver prefix scan.
  Outro caso a conferir: com um único slot e sem carry anterior, o report usa o buffer cru e o acumulador GPU é
  preenchido com zero (`:298-330,341`); o caminho CPU, por outro lado, acrescenta `amend_value` ao report
  (`query_cache/query_cache.h:281-282`). Após sincronizar e recomeçar sem reset do guest, uma segunda fatia única
  não pode perder a anterior no resultado GPU só porque a correção CPU existe. Não afirmo valor medido desse caso.
  **Requisito para fechar:** tabela de transições/fronteiras (report, pausa, submissão, WFI, reset do guest e
  conclusão assíncrona), com quais slots foram copiados/consumidos e qual parcial cada consumidor usa; preservar a
  fatia posterior ao último report e impedir dupla soma. Incluir o ramo Qualcomm/ARM/Turnip: em `:240-244` ele
  limpa as filas e retorna **antes** de scan, replicação, amend e abandono. Um mecanismo que dependa desses passos
  para liberar bancos ou preservar a parcial não se aplica automaticamente a esse ramo (Q4).

**Respostas às perguntas e direção da investigação:**

| Pergunta | Resultado por leitura e possibilidade de mudar o mecanismo |
| --- | --- |
| **Q1** | Já há queries multibanco. **Sim, pode mudar:** é preciso resolver/provar ordem após reciclagem, fronteiras de 256/2048, retenção e redução de recursos (B1). O “sim” não autoriza reutilizar o scan sem essa prova. |
| **Q2** | Presync roda quando há report pendente e pode encontrar corrente mais longa/aberta; ele a pausa. SyncWrites publica os buffers preparados, não soma a corrente por si (`vk_query_cache.cpp:221-229`). **Sim, pode mudar:** a posição/abrangência do checkpoint e o carry CPU/GPU são parte do mecanismo (B2). |
| **Q3** | **Pode mudar**, se a investigação achar que a nova retenção exige outra fronteira de consumo/liberação. Há proteção além das refs: `SamplesQueryBank::IsDead` também exige `scheduler.IsFree(last_used_tick)` (`vk_query_cache.cpp:77-84`). Buffers de resolução são membros persistentes e reaproveitados por tamanho (`:547-590`), não destruídos a cada submissão. Não constatei UAF nem prova de que Abandon era necessário para evitá-lo. Rastrear refs, tick, cópias, Pop e callbacks antes de alterar esse ciclo. |
| **Q4** | **Sim, pode mudar:** o early return de `:240-244` não executa o mecanismo de resolução normal; o condicional host também tem bypass nesses drivers (`:1526-1531`). Fechar como o caminho CPU preserva valor e libera recursos sem depender dos passos omitidos; não declarar esses drivers validados pelo Windows/NVIDIA. |

**[D] Lifetime e dono:** manter bancos referenciados é a direção correta, mas refs por si não são toda a prova.
`Free` fecha refs (`vk_query_cache.cpp:500-515`); reports e réplica adicionam refs (`:364-365,534-535`);
`PopUnsyncedQueries` lê os resultados e soma (`:385-405`). `SyncOperation` só enfileira a função
(`fence_manager.h:73-75`); o release faz Pop **antes** dos callbacks (`:227-231`), no caminho de fencing.
O fechamento deve conservar essa ordem e os donos atuais: trás grava estado/commands, worker executa os comandos,
fencing consome resultados e callbacks. Não mover a soma para consulta concorrente a caches ou criar espera que
segure recurso do produtor. Nenhuma corrida nova é demonstrada por esta revisão.

**[D] Precisão e escopo:** `StartCounter` só usa `VK_QUERY_CONTROL_PRECISE_BIT` com nível High
(`vk_query_cache.cpp:178-180`; efeito já inventariado em 3.5 do plano). Separar “não perder/duplicar a acumulação
das fatias host” de “contagem numérica exata do hardware em todos os níveis”. Não prometer esta última pelo conserto
do reset nem mudar silenciosamente o nível/flag no mesmo item. Preservar o reset explícito do guest, habilitação,
pausa/retomada e os dois destinos do resultado (memória na GPU e publicação CPU).

**[D] Teste e diagnóstico:** a lógica pura deve ser a contabilidade **usada pela produção**, com fake apenas nos
recursos, não uma segunda implementação que passa sozinha. Cobrir os casos de 7.5 mais reports intermediários,
cauda sem report, ciclos de WFI, reciclagem fora da ordem numérica, 256/257 e 2048/2049 fatias, reset entre dois
reports e liberações atrasadas. Mutações precisam derrubar por asserção (AGENTS 5.3). Se a extração for inviável,
o codador para e registra o efeito/escopo da alternativa antes do fechamento; o diagnóstico Windows precisa
verificar os **valores** e retenção/liberação correspondentes. Contar apenas queries que cruzaram submissão e
conferir imagem não prova a invariante. O teste Vulkan real continua necessário para as partes não exercitadas pela
lógica pura (ordem de gravação, cópia/resolução e lifetime), com limites de plataforma declarados.

**[D] Validação e interferência:** build MSVC e testes Windows; manter o A/B FE/Bananza proposto, na mesma cena e com
configuração efetiva registrada, contra o pai da futura mudança. Confirmar que o caso de contagem atravessada foi
exercitado; frequência zero não valida a correção. Diagnóstico temporário desligado por padrão, com guarda no caminho
quente, chave/destino registrados; declarar qualquer pausa/flush/Finish extra que acrescente (o próprio Finish é um
ponto afetado). Usar medição sem essa interferência para custo normal, ou qualificar o custo instrumentado.

**Onde seguir/parar:** o codador investiga **agora, antes do fechamento**, Q1–Q4 e os contraexemplos B1/B2,
com `arquivo:linha`, alternativas necessárias e o que continua hipótese; sem implementar a troca de reset pelo
rascunho. O planejador confere os resultados e fecha o desenho, conforme AGENTS 2. Volta ao revisor antes de codar
somente pelos gatilhos de delta dessa seção. A investigação não exige terminar A3/A4 nem autoriza mudar seu escopo.

**Verificação desta rodada:** somente leitura de 7.5/7.5.1, AGENTS, handoff e contratos de arquitetura 2.2; scheduler,
streamer, bancos/pool, cache de queries, scan e shaders, fence manager, reset/habilitação no rasterizador e engine.
Nenhuma compilação, harness, sonda, mutação, execução de jogo, MSVC ou A/B: só leitura por pedido do usuário;
`SamplesStreamer`/Vulkan não compila na nuvem. Referência externa #121 não reconsultada e nenhum port feito.
`git diff --check` limpo; só documentação alterada.

#### 7.5.3 Investigação anterior ao fechamento (codador, 2026-11-08, base `f4672da`)

**Entrega: investigação e proposta, não desenho fechado.** Q1–Q4 mudam o mecanismo: **só substituir reset por
pausa não basta**. B1/B2 são contraexemplos válidos da representação/resolução atual; não foram observados em jogo.
Nenhum fonte, teste, shader ou A3/A4 foi alterado. O planejador precisa conferir esta proposta e fechar o desenho;
os gatilhos de delta de AGENTS 2 continuam valendo. Caminhos abaixo relativos a `src/video_core/`:
`V` = `renderer_vulkan/vk_query_cache.cpp`, `C` = `query_cache/query_cache.h`,
`P` = `renderer_vulkan/vk_compute_pass.cpp`, `S` = `host_shaders/queries_prefix_scan_sum.comp`,
`N` = `host_shaders/queries_prefix_scan_sum_nosubgroups.comp`. Assim, por exemplo, `V:306` identifica arquivo:linha,
não referência a um relato externo. Linhas conferidas nesta base.

**Graus:** “verificado” significa leitura do código, ou a sonda aritmética explicitamente indicada; não execução
Vulkan. “Proposta” é mecanismo a conferir/validar, ainda hipótese de implementação e custo, sem medição.

**Q1 / B1 — bancos, ordem e fronteiras (verificado).**

- A cadeia lógica já atravessa bancos: `V:451-497`; cada abertura acrescenta um slot e uma referência, e
  `ApplyBankOp` segue `next_bank`, respeitando `Size()` de cada banco (`V:411-425`). O fechamento antecipado no
  commit muda `bank_size` para os slots realmente usados (`V:376-382`, `query_cache/bank_base.h:55-60`).
  Portanto nem todo banco intermediário contém 256 slots. Não se pode calcular o endpoint usando divisão por 256.
- `BANK_SIZE=256` (`V:43`) é capacidade física, não teto lógico. Começando em banco vazio, 256 fatias cabem nele;
  a 257ª usa outro. Começando em `1:255`, a **segunda** já atravessa. Bancos novos crescentes podem esconder o erro:
  `ApplyBanksWideOp<true>` agrupa a união min/max por banco e itera `std::map` por índice físico (`V:429-447`);
  a cópia concatena essa ordem (`V:256-284`). O report calcula início + `size_slots-1` (`V:306-312`), presumindo
  que todas as fatias de seu intervalo estão contíguas e na ordem lógica no buffer.
- Reciclagem permitida: banco 0 fechado, sem refs e tick concluído; banco 1 corrente chega ao slot 255. O próximo
  banco pode ser o 0 (`query_cache/bank_base.h:80-91`, `V:82-84`), formando `1:255 → 0:0`. Para um report dessas
  duas fatias, a cópia põe `0:0` em byte 0 e `1:255` em byte 8. A fórmula do endpoint devolve **byte 16**, após
  os 16 bytes copiados. O buffer mínimo tem 2048 elementos (`V:549`), então não é necessariamente acesso fora
  da alocação: é leitura de posição **não preenchida por essa resolução**. Sonda aritmética confirmou o offset.
  A soma CPU segue a cadeia e é comutativa (`V:398-404`), logo não sofre esse erro de ordenação do prefixo GPU.
- Mesmo corrigindo o endpoint para a localização física final, um prefixo na ordem física não representa um prefixo
  temporal. Reports intermediários, resets e carry exigem um mapeamento lógico explícito. União de reports tampouco
  prova cobertura da corrente: `num_slots_used` conta todas as aberturas (`V:475`), mas a cópia só enumera
  `pending_sync` (`V:256`), inclusive intervalos reescritos/invalidados que só depois são filtrados (`V:292-296`).

**Os dois scans e 2048/2049 (verificado por leitura; sem compilação/execução dos shaders).**

| Fronteira/caminho | O que o código faz e consequência |
| --- | --- |
| Seleção | `P:441-446` escolhe S somente com basic/arithmetic/shuffle/shuffle-relative; N é um caminho real, não mero fallback teórico. |
| 256/257 | Um dispatch ainda; não resolve o problema da ordem dos bancos. S trabalha com 8 resultados por invocação e 256 invocações (`S:43-46`), N com 4 e 512 (`N:41-44`). |
| 2048 | Um dispatch completo (`P:463-464`). S executa scan local + entre subgroups (`S:125-170`); isso não prova toda largura de subgroup suportada. N tem defeito aritmético independente: em cada uma das 11 etapas só 512 invocações atualizam um elemento (`N:87,101-109`), embora haja 2048 elementos. O índice 2047 nunca é destino: nas etapas 0–9 o maior destino é 1023; na 10, 1535. Com 2048 entradas iguais a 1 e carry zero, seu resultado permanece **1**, não 2048. |
| 2049 | Dois dispatches, offsets 0 e 2048, limites locais 2047 e 0; min/max de reset continuam globais (`P:460-493`). S compara índices **locais** com min global (`S:88`) e deriva a invocação que grava carry do limite local (`S:94-110`). Ex.: reset global em 2048, min=max=2048: no segundo dispatch o elemento local 0 recebe o carry anterior, embora devesse começar em zero. N usa offset global para escolher base (`N:73`), mas lê `input_data[2048+...]` de arrays declarados com **2048** posições (`N:46-51,83`); também indexa `shared_data[max-1]` global numa memória compartilhada local (`N:132`). Não é suporte válido a uma segunda partição. |
| Última partição incompleta | Ambos carregam/gravam 2048 posições, sem guarda por quantidade (`S:91-92,122-123`, `N:82-83,124-125`). As alocações arredondam para potência de dois (`V:549-563`), mas os descritores expõem só `number_of_sums*8` (`P:467-468`). Para 257 ou 2049, acessos excedem o intervalo descrito; padding de alocação não prova validade nem inicialização. |
| Reset no meio | Os shaders adicionam o carry só antes do primeiro reset e subtraem o prefixo do último reset **para atualizar o carry** (`S:88-110`, `N:73,128-136`). Não subtraem esse prefixo de cada report posterior ao reset; não basta consertar os offsets de partição. |
| Dependência entre dispatches | O carry é SSBO compartilhado. A barreira posterior inclui compute-write → compute-read (`P:452,483-505`), portanto seria errado afirmar que não há dependência para leitura do carry. Não inclui destino SHADER_WRITE; a anterior tem origem TRANSFER_WRITE (`P:477-481`). Conferir também escrita/reuso do carry e snapshots na nova resolução; essa leitura não demonstra uma falha de barreira em execução. |

Sonda temporária Python, sem arquivo incorporado: simulação literal por etapas de `rd_id/wr_id` de N com vetor de
2048 uns deu endpoints 256→256, 257→257, 2048→1. Isso verifica o defeito de índice da aritmética determinística;
não é teste do shader real, de barreiras ou dos reports. Não se conclui que os casos 256/257 estejam corretos em Vulkan.

**Q2 / B2 — tabela do comportamento atual (verificado).** `F` abaixo é a lista lógica corrente; report guarda
snapshot do prefixo existente naquele instante. `A_cpu=amend_value`, `T_cpu=accumulation_value`;
`A_gpu` é o SSBO `accumulation_buffer`. Não são a mesma variável nem são atualizados na mesma fronteira.

| Evento/fronteira | Slots copiados/consumidos e estado resultante | Consumidor/parcial |
| --- | --- | --- |
| Habilitar/retomar | `C:190-200` chama Start; se não iniciado, reserva **novo** slot, estende F e grava BeginQuery (`V:169-183,472-497`). | Nenhuma publicação; preserva F enquanto não houver abandono. |
| Pausa/fim de render pass | EndQuery uma vez, `has_started=false`; não soma nem libera F (`V:187-195,213-214`, `vk_scheduler.cpp:489`). | Nenhum carry muda. Próxima retomada acrescenta slot, não reutiliza resultado já encerrado. |
| Report R | Pausa, duplica descrição de F e refs, põe R nas filas GPU/CPU (`V:345-369`); F continua viva e pode crescer. Sem F, R é zero marcado final (`V:356-358`). | Callback CPU é registrado depois (`C:265-312`); snapshot ainda não é valor final. |
| Submissão host atual | `vk_scheduler.cpp:388,469-471` chama Reset, que pausa, libera F e agenda zero de A_cpu/T_cpu; marca checkpoints e limpa `accumulation_since_last_sync` (`V:198-210`). Reports já criados conservam suas próprias refs. | Perda da continuidade entre submissões; GPU não recebe FillBuffer de zero nesse Reset, depende da resolução posterior. A troca por Close é necessária, insuficiente. |
| WFI sem report pendente | `C:363-374` pode retornar; mesmo chamado, Samples Presync retorna em `V:235`. | Não cria checkpoint; query longa sem report continua retendo F. |
| WFI com reports, ramo normal | Pausa; copia união dos reports, não F inteira; classifica report em cru ou scan por `accumulation_since_last_sync || size_slots>1` (`V:256-325`). Scan usa `num_slots_used`; sem multi, zera A_gpu (`V:327-330`). Depois replica F inteira para CPU, agenda `A_cpu=T_cpu`, abandona F, zera contadores de lote (`V:334-342,518-544`). | `SyncWrites` apenas publica descritores preparados (`V:221-229`). CPU ainda não consumiu queries; carry GPU pode cobrir quantidade diferente da réplica CPU. |
| Commit de flush/fence | `C:465-495` faz WFI, agenda unregister e move filas CPU; Push pausa e fecha banco (`V:376-382`). | Nenhuma soma CPU nesse passo. `SyncOperation` só enfileira (`fence_manager.h:73-75`). |
| Reset explícito guest | `engines/maxwell_3d.cpp:657-673` → `vk_rasterizer.cpp:854-860` → `V:198-210`. Abandona corrente; reports antigos permanecem, zero CPU é callback ordenado; checkpoints min/max guardam só primeiro/último reset do lote. | Nova época lógica, mas não há snapshot de carry próprio por época na representação atual. Não invalida retroativamente reports anteriores. |
| Conclusão assíncrona | Fencing espera fence real, Pop antes de callbacks (`fence_manager.h:260-265`; equivalente síncrono `:227-231`). Pop consulta query pool com WAIT (`V:86-90`), soma **cada snapshot inteiro**, marca final (`V:392-405`). Callback de R soma A_cpu, grava T_cpu e guest (`C:281-289`); réplica soma A_cpu, grava T_cpu e libera (`V:538-544`); depois amend copia T_cpu. | Não se somam reports cumulativos entre si: cada um recebe o mesmo amend de entrada do lote. Ordem de callbacks importa para reset/carry. Recursos dos reports saem no unregister posterior (`C:334-357`). |

**Qual parcial cada consumidor usa hoje (verificado):**

- **GPU (buffer cache, inclusive comandos/dados e condicional host):** usa só cópia do buffer cru ou prefix scan
  + A_gpu, conforme `V:298-325`; `SyncValues` copia offsets para buffers do guest no host (`V:1647-1656,1682-1698`).
  Não consulta A_cpu. Condicional de um valor chega a `HostConditionalRenderingCompareBCImpl`, que obtém o buffer
  sincronizado e resolve o predicado (`V:1475-1481,1445-1464`); não lê `query->value` para corrigir o carry.
- **Publicação CPU por callback:** snapshot cru somado em Pop, depois A_cpu (`V:398-405`, `C:281-289`);
  com timestamp grava 64 bits + timestamp, sem timestamp trunca para 32 bits. T_cpu recebe o resultado; só o amend
  agendado no checkpoint o torna base da próxima resolução (`V:335`). Não há soma CPU na mera submissão de comandos.
- **SemiFlush de leitura:** `query_cache/query_cache_base.h:65-72` usa `C:564-581`: quando final, copia
  `query->value` diretamente, sem adicionar amend ali. Como Pop marca final antes dos callbacks, esse flag sozinho
  não distingue cru de absoluto. A possibilidade de observação nessa janela é **hipótese de concorrência**, não
  corrida reproduzida; a proposta deve tornar o valor imutável/absoluto antes de anunciá-lo final, evitando depender
  dessa janela. `RequestGuestHostSync` libera fences (`C:585-586`), não é um novo cálculo de carry.
- **Fence relaxada:** `fence_manager.h:81-94,123-129` pode executar a operação antes do Pop; `C:273-279` detecta
  ausência do resultado e loga erro. É limite preexistente, não prova de publicação correta nesse modo. Um desenho
  que prometa a invariante para todo consumidor deve explicitar quando reports de amostras exigem conclusão real;
  adiar esses reports altera o custo/semântica desse modo e precisa constar do fechamento, sem mudar payloads de passagem.

**Contraexemplos B2 detalhados (deduções dos caminhos, valores não medidos em GPU):** as sequências abaixo
isolam Presync/Pop/callbacks, sem reset host adicional; ao precisar submeter para concluir, pressupõem a troca
proposta por pausa. No código atual, essa submissão acrescenta o reset já identificado e pode apagar também a
parcial CPU. São contraexemplos à suficiência da troca isolada, não relatos de execução do código modificado.

1. `reset → A → R1 → B → WFI`: R1 referencia A, F contém A+B. Só A é copiado; há dois slots usados. Se R1 tem
   um slot e não há carry, nem há scan: R1 GPU=A, A_gpu=0. A réplica CPU contém A+B e, após conclusão, A_cpu=A+B.
   Com `→ C → R2 → WFI` sem reset/submissão, R2 CPU=A+B+C, mas GPU usa cru C (o flag ficou false).
   Se R1 já tinha várias fatias, o scan passa a ler também a cauda não copiada ao calcular carry (`V:256,324,334`).
   A cauda não pode simplesmente ser descartada nem ser incluída retroativamente no valor de R1.
2. Mesmo sem cauda: `reset → A → R1 → WFI/conclusão → B → R2 → WFI`. Um slot em cada resolução:
   CPU R2=A+B, GPU R2=B; o FillBuffer de zero e o flag false são suficientes para a divergência (`V:298,327-341`).
3. `reset → A → R1 → reset → B → R2 → WFI`, com A/B de um slot, sem submissão intermediária: ambos reports
   são classificados como crus (`size_slots=1`, flag false), então A/B podem sair certos **nesse caso**. Mas com
   A de duas fatias e B de duas, ambos usam scan: o prefixo de R2 inclui A+B, embora o reset peça B. Subtrair A
   só do carry final não corrige o report (`S:92,107-110`, `N:125,132-136`). É necessário separar épocas no lote.
4. Reports múltiplos sem draws novos não representam deltas distintos: duplicam F (`V:360-365`). Somá-los como
   se cada report fosse trabalho novo duplica contagem. O checkpoint precisa de cursor de slots consumidos,
   não de contador de reports. WFI repetido sem novos slots também não pode consumir o carry de novo.

**Q3 — retenção, abandono e recursos (verificado; ausência de UAF não provada em execução).**

A corrente tem uma ref por slot (`V:474`), cada report e réplica adicionam suas refs (`V:364-365,534-535`);
Free as retira (`V:500-515`). Banco só recicla fechado + refs zero + tick livre (`query_cache/bank_base.h:63-64`,
`V:77-84`). Assim, pausar sem abandonar **retém** os bancos; não há evidência de que abandonar a cada submissão
seja necessário para evitar UAF. Pop termina de ler antes dos callbacks de réplica/unregister liberarem refs
(`fence_manager.h:263-265`, `V:538-544`, `C:480-495`). Essas proteções não autorizam reutilizar buffers sem garantir
ordem de todas as cópias/leituras: os buffers cru/intermediário e carry são persistentes, reutilizados por tamanho
(`V:547-590`), não destruídos na submissão. Uma implementação nova precisa de barreiras de reuso ou buffers por
pacote com aposentadoria pelo tick/consumo CPU; refs de bancos não protegem por si os VkBuffers.

Hoje não há limite finito de retenção para query legítima longa sem report: Presync retorna (`V:235`); refs da
corrente impedem reciclagem, e pool cresce (`query_cache/bank_base.h:80-91`). O pool só tenta reciclar o índice da
frente da fila, portanto um banco velho preso pode provocar alocações mesmo com outros mortos. Buffers de resolução
retêm o maior tamanho de cada classe até destruição; 32 entradas de tabela não são política segura de limite
(`V:549-587`: não há guarda para expoente >=32, nem para estreitamentos de offset/uniform para u32 em
`V:278`, `P:490-493`). **Não atribuir um teto seguro ao sistema atual.** Custos crescem com slots vivos,
reports duplicados e classes de buffers; não foram medidos.

**Q4 — Qualcomm proprietário / ARM proprietário / Mesa Turnip (verificado, não validado nessas GPUs).**

`V:238-244` pausa, limpa `pending_sync` e stash e retorna antes de cópias, scan, réplica, amend, abandono e zeragem
do lote. A fila CPU criada pelo report permanece (`V:368`); Pop soma o snapshot e callbacks publicam. Como F não é
abandonada no WFI, reports posteriores continuam incluindo suas fatias anteriores; A_cpu não avança pelo checkpoint
normal. Isso pode manter o valor CPU cumulativo enquanto F vive, mas retém seus bancos sem redução automática.
A submissão **atual** ainda os abandona/zera; só trocar por pausa transferiria essa retenção ilimitada para intervalos
entre resets. Não se pode depender da réplica/carry normal para esses drivers.

O bypass de dois valores em `V:1529-1531` encerra condicional host e retorna **true**: em
`engines/maxwell_3d.cpp:603-606` isso significa `execute_on=true`, não fallback CPU exato. Além disso o caminho de
**um** valor `V:1475-1481` não tem esse filtro de driver e ainda lê buffer cache. Logo não está provada correção do
consumidor GPU/condicional nesses drivers; publicação CPU eventual não resolve a visibilidade GPU no WFI. Não há
base para declarar esses drivers cobertos por NVIDIA/Windows. O motivo histórico do workaround e a viabilidade de
CopyQueryPoolResults nesses drivers continuam **hipóteses não investigadas externamente**; nenhum port do #121.

**Proposta de mecanismo para cumprir 7.5.1 (a conferir pelo planejador; não implementada).**

A unidade deve ser um **segmento de fatias ainda não consumidas de uma época de reset**, com sequência lógica
monotônica independente do índice do banco. O estado guarda época, cursor consumido, fatia ativa/fechada,
referências aos segmentos e snapshots de report `(época, posição final)`. Reset cria outra época; não apaga snapshots
anteriores. Um único caminho de checkpoint é usado por report, WFI e pressão de recursos, inclusive sem report.
A submissão só pausa; pode disparar checkpoint pelo limite, nunca reset lógico.

1. No **report**, fechar a fatia e fazer checkpoint exatamente até sua posição antes de aceitar trabalho posterior;
   o snapshot passa a apontar para um total absoluto imutável. Reports sem novos draws reaproveitam esse total
   (inclusive zero após reset), em vez de somar o prefixo novamente. Na **pausa/submissão**, só terminar a fatia;
   na retomada abrir outra. No **WFI**, consumir também a cauda sem report num checkpoint próprio, sem alterar
   snapshots anteriores. No **reset**, descartar apenas a cauda que não tem consumidor e abrir total zero da nova
   época; snapshots antigos continuam vivos até conclusão. Na **conclusão**, finalizar os totais CPU na sequência
   de checkpoints e publicar/liberar cada snapshot uma vez. Nada busca resultado de query ainda ativa.
2. Resolver cada segmento limitado em **ordem lógica**, fornecida por spans explícitos `(banco, geração, início,
   quantidade, offset lógico)`. Copiar uma vez cada slot desde o cursor anterior. Reports não indexam soma por
   `start_bank + size_slots`; apontam para o total imutável de seu checkpoint. Reduzir a soma do segmento a um u64
   e adicionar ao total da época: `T(e,k)=T(e,k-1)+sum(segmento_k)`, aritmética u64; reset só muda e.
   Uma redução serial GPU simples por segmento é alternativa conservadora ao prefix scan: não precisa de prefixos
   intermediários porque o report já fecha um segmento. Se mantiver scan, corrigir **ambos** shaders, cobertura,
   padding/descritores, reset e dependências; não reutilizar o scan atual como prova.
3. GPU mantém carry por época e snapshots imutáveis para os reports; uma única fatia também passa pelo **add do
   carry**, sem bypass cru nem zeragem por ser curta. Cada checkpoint escreve novo total e snapshot antes de
   publicar no buffer cache. CPU recebe os **mesmos spans/cursor**, soma deltas após GetQueryResults, e encadeia
   totais por época na ordem de eventos do fencing; cada report usa seu total absoluto, não `amend_value` global
   mutável. Marcar final só depois de absoluto para callback **e** SemiFlush. CPU/GPU usam a mesma fórmula, não
   necessariamente o mesmo armazenamento. Cauda B fica no checkpoint seguinte a R1; nenhum consumidor de R1 vê B.
4. Limite candidato concreto para fechar: **256 fatias por segmento**, no máximo **8 pacotes em voo** por streamer,
   contando pacotes de report/reset e os que ainda aguardam publicação CPU, não só queries abertas. Cada report
   mesmo sem novas fatias precisa ou compartilhar snapshot com lifetime contado, ou ocupar esse orçamento.
   No limite, pausar, selar/enfileirar o pacote (inclusive sem report), submeter e aposentar o mais antigo antes
   de reservar mais. A espera só cobre trabalho Vulkan **já submetido**, não espera guest nem segura mutex de
   cache/guard de fence necessário ao consumidor. Não chamar Finish/Flush recursivamente de SubmitExecution:
   pressão é tratada antes da reserva no dono de gravação; submissão apenas fecha operações já preparadas.
   Snapshots mantidos pelo cache após publicação devem perder refs aos slots e guardar só valor absoluto;
   mapas de endereços guest continuam custo separado do cache, não justificativa para reter query pools.
   Falha de alocação/device loss/limite inválido é erro explícito, nunca reset disfarçado. Constantes são proposta,
   não orçamento medido: fechá-las ou escolher outras antes de implementar.
5. Lifetime: pacote possui refs dos bancos até completar **CPU Pop + cópia/redução GPU**, usa geração para recusa
   de ID reciclado, e snapshots/carry não são sobrescritos antes de seus consumidores. Quando a corrente é
   transferida a um pacote, suas refs passam a ele; abandonar não libera dados não consumidos. Fazer progresso
   de aposentadoria pelo protocolo do fencing atual, sem mover dono dos caches/scheduler, sem consulta na frente
   do split e sem depender de Composite como dono. `fence_manager.h:263-265` é a ordem a preservar, não autorização
   para compartilhar novos campos mutáveis sem sincronização. Caps incluem épocas antigas ainda em voo.
6. Nos três drivers especiais, o checkpoint CPU e sua aposentadoria devem existir **mesmo sem scan GPU**. Opção
   conservadora: no WFI/consumidor GPU, submeter/esperar pacote e total CPU, subir snapshot absoluto ao buffer cache
   antes de continuar; condicional deve usar esse valor ou fallback CPU realmente sincronizado. Isso substitui o
   early return para reports de amostras; não habilita às cegas o caminho GPU evitado pelo workaround. O mesmo
   total CPU atende leitura e callback. O fechamento deve incluir reports de amostras que hoje são publicados cedo
   por fence relaxada: ou exigir conclusão para eles, com custo declarado, ou delimitar explicitamente a concessão
   já existente; não alegar invariante universal com `IsFinalValueSynced` falso.

**Por que a proposta satisfaz a contabilidade (argumento, não validação de implementação):** cada slot pertence a
um único segmento da época e avança o cursor uma vez; por indução, cada T é a soma desde o reset até seu checkpoint.
Report referencia o T de sua posição, sem depender dos checkpoints posteriores. Pausa/submissão só particionam essa
soma; pressão troca slots por total, sem apagar parcelas. Reset separa épocas e conclusão atrasada não muda o total
de outra época. A prova depende de cópias corretas, ordem/barreiras, lifetime e progresso da espera descritos acima;
ainda precisa dos testes Vulkan. Precisão do valor individual continua a da flag atual High (`V:178-180`), sem mudar
política de precisão nem prometer exatidão numérica do hardware com query não precisa.

**Alternativas e custos (estimados, não medidos):**

| Alternativa | Condição para cumprir a invariante | Custo/limite |
| --- | --- | --- |
| Segmentos + redução GPU proposta | Consertar representação e publicar carry/snapshots por época; caminho CPU especial sincronizado. | O(slots) cópias e soma; um dispatch por checkpoint com trabalho novo, refs/metadata O(slots em voo + reports). Report força checkpoint mais cedo; 256/8 limitam retenção a até 2048 fatias em pacotes, mais a construção limitada do corrente, e podem introduzir waits. Desempenho da redução serial/dispatch por report precisa A/B. |
| Preservar prefix scan em lotes | Mesmos spans/épocas/cursor e cap; corrigir S/N e barreiras, snapshots e cauda. | Menos dispatches por report se agrupar; mais complexidade de prefixos segmentados, descritores/padding e testes de subgroups; duas implementações GPU a validar, checkpoints <=2048 ou algoritmo multietapas correto. Cap não é reset. |
| Resolver tudo na CPU em cada fronteira necessária | Checkpoints/épocas idênticos; esperar conclusão, somar spans e subir valor antes de consumidor GPU. | Elimina os dois scans; maior número de submissões/esperas/readbacks/uploads e serialização CPU/GPU, inclusive WFI/report. Correto em princípio sem depender do scan, mas viabilidade/custo nos drivers especiais requer hardware. Bom caminho conservador, não “sem custo”. |
| Reter tudo até report/reset | Ordenação/scan/carry ainda precisam de correção; report não consome cauda futura. | Crescimento sem limite em query sem report; report repetido pode custar O(prefixo) CPU. Só serve se declarar limite com erro explícito, ou acrescentar redução/backpressure; reset por BANK_SIZE e descarte silencioso não atendem 7.5.1. |

**Extração pura usada pela produção: viável, com escopo maior que trocar uma chamada (proposta).** Extrair um
planejador de eventos/contabilidade sem Vulkan: recebe Start/Pause/Report/WFI/Submit/GuestReset/Complete e IDs de
recursos com geração; produz segmentos ordenados, snapshots de época, ações de reduzir/publicar/aposentar e estado
de orçamento. O streamer **deve usar essas decisões**, inclusive mapa de offsets/cursor e adição u64; o fake fornece
somente valores dos slots, alocação/ticks e atraso de conclusão. Totais CPU e pedidos ao redutor GPU derivam dos
mesmos segmentos; não testar um modelo que mantém outra lista/ordem que a produção ignora. Pool e APIs Vulkan,
gravação de comandos, shaders/barreiras e sincronização entre threads ficam no adaptador e exigem validação real.
Não se extraiu código agora; não há prova de tamanho final do diff nem teste novo declarado como cobertura.

Casos obrigatórios do futuro teste: B1 `1:255→0:0`, bancos fechados parcialmente e gerações recicladas; 256/257 e
2048/2049 fatias com partições distintas; B2 R1/cauda B, carry após fatia única, WFI repetido e sem report, múltiplos
reports no mesmo ponto, reset entre reports de várias fatias, zero após reset, conclusão atrasada de época anterior,
reports reescritos/invalidados e liberação após dois consumidores, cap sem reports e cap com muitos reports/épocas.
Comparar absoluto CPU e entradas/saídas do redutor GPU com soma de referência, incluindo overflow u64. Mutantes:
ordem física, endpoint antigo, cursor não avançado, cauda perdida/dupla, raw sem carry, reset afetando época antiga,
free antes do segundo consumidor e cap zerando. Cada um deve derrubar asserção pelo executor comum.

**Verificação desta entrega e próximo passo.** Leitura dos caminhos citados, duas sondas aritméticas temporárias
(offset reciclado e índices de N), `git diff --check`; nenhum harness de produção, mutação, sanitizer, MSVC, shader,
Vulkan, jogo ou A/B. Não se alterou código a compilar; `vk_query_cache.cpp`, `vk_compute_pass.cpp`,
`vk_scheduler.cpp` e templates de C foram apenas lidos (Vulkan não compila nesta nuvem, AGENTS 6).
O planejador confere e escolhe mecanismo, caps/esperas e alcance dos drivers/fences; novo mecanismo/contrato/thread
não visto exige delta ao revisor antes de codar. Depois: teste puro realmente compartilhado + mutações e teste Vulkan
com valores CPU/GPU, duas variantes do scan se mantidas, retenção/ticks/reciclagem e drivers especiais em hardware
próprio. Windows/NVIDIA não valida Qualcomm/ARM/Turnip. A/B FE/Bananza contra pai da futura mudança, nas mesmas
cenas/configuração e com diagnóstico que confira **valores**, não só frequência de travessia; declarar submits/waits
extras e medir custo normal sem instrumentação perturbadora. Nenhuma implementação autorizada por esta subseção.

#### 7.5.4 Decisão do planejador sobre 7.5.3 (2026-11-08, árvore `6f694f6`)

**Conferido:** a investigação mostra que trocar reset por pausa não basta (B1 ordem física/reciclagem e endpoint por
`start_bank + size_slots`; B2 cauda depois do report, bypass da fatia única, ramo dos três drivers). A proposta
(segmentos por época com cursor, snapshots absolutos, redução em ordem lógica, limites 256/8 com aposentadoria, CPU
e GPU pela mesma contabilidade) é coerente com a invariante de 7.5.1, mas é **um mecanismo novo** para o cache de
queries: estruturas, esperas por pressão de recursos e caminho próprio para os três drivers. Pelos gatilhos de AGENTS 2
voltaria ao revisor como delta antes de codar, e a implementação é grande, de risco (queries condicionam desenho e
lógica do jogo) e com custo a medir.

**Decisão: adiar o conserto e medir antes se ele importa nos nossos jogos.** O efeito de 7.5 em FE, Bananza e
Pokopia é hipótese: o relato externo é de outro jogo (OoT). A primeira fatia da pipeline preserva as submissões
(`architecture-plan.md` 5.2.2, item 4), então 7.5 não bloqueia a linha principal.

**Passo seguinte (classe localizada, diagnóstico sob `BackStats::Enabled()`):** contar, por relatório,
(a) quantas vezes a submissão zera o contador de amostras **com uma query de amostras aberta ou com fatias ainda não
reportadas** (`EndPendingOperations`, `vk_scheduler.cpp:469-471`; estado do `SamplesStreamer`), e (b) quantos reports
de amostras o jogo pede (`WriteCounter` do streamer, `vk_query_cache.cpp:345`). Uma linha no relatório do BackStats;
nada muda em execução. Isso não valida conserto nenhum (T1.3/7.5.2: frequência não prova correção); serve só para
priorizar: com (a) = 0 nos três jogos, 7.5 fica como lacuna conhecida de prioridade baixa; com (a) > 0, a proposta de
7.5.3 vai ao revisor como delta e entra na fila depois do A3/A4.

#### 7.5.5 Escolhas do planejador para o mecanismo de 7.5.3 (2026-11-08; delta ao revisor antes de codar)

**Mudança de prioridade (usuário, 2026-11-08):** o conserto pesado entra agora, sem esperar o diagnóstico de 7.5.4. O
relato externo do defeito (flashes brancos de um quadro) é justamente do Ocarina, que o usuário quer jogar junto com o
FE. O diagnóstico de 7.5.4 vira parte da validação (contar e conferir valores), não um portão.

**Mecanismo escolhido:** o de 7.5.3, itens 1–6, com estas escolhas fechadas:
1. **Redução serial na GPU por segmento** (primeira linha da tabela de alternativas), não o prefix scan atual: cada
   checkpoint fecha um segmento em ordem lógica e soma no total da época. Os dois shaders de scan saem do caminho de
   amostras (não são corrigidos nem reaproveitados como prova). Se a redução por dispatch custar acima do orçamento no
   A/B, a alternativa é agrupar segmentos, não voltar ao scan.
2. **Limites iniciais 256 fatias por segmento e 8 pacotes em voo por streamer**, como constantes nomeadas, com erro
   explícito (nunca reset) em falha de alocação ou limite inválido; o A/B decide se mudam.
3. **Três drivers especiais (Qualcomm/ARM/Turnip):** checkpoint e total pela CPU (item 6 de 7.5.3), substituindo o
   retorno antecipado para amostras; declarado como não validado no hardware (o usuário só tem NVIDIA).
4. **Fence relaxada:** manter a concessão existente e **delimitá-la** por escrito (reports de amostras publicados cedo
   continuam sem `IsFinalValueSynced`), sem esperas novas; a invariante vale para os demais caminhos.
5. **Contabilidade pura compartilhada** (extração de 7.5.3): obrigatória; o streamer usa as decisões dela, e os casos e
   mutantes listados em 7.5.3 são o mínimo.
6. Validação: build e `tests.exe`; diagnóstico com valores (não só frequência), desligado por padrão; A/B FE no ponto
   de medida e uma cena do Bananza contra o pai; Ocarina quando bootar (`docs/ocarina-plan.md`).

**Pergunta ao revisor (só o delta):** o mecanismo de 7.5.3 com as escolhas 1–5 cumpre 7.5.1 e as exigências de 7.5.2?
Algum [B] na redução serial, nos limites com aposentadoria, no caminho CPU dos três drivers ou na delimitação da fence
relaxada?

#### 7.5.6 Revisão do delta 7.5.3/7.5.5 (revisor, 2026-11-08, árvore `eb36db3`)

**Veredito: mecanismo aceito para o fechamento, sem [B] novo no delta.** O planejador pode consolidar 7.5.3
itens 1–6 com as escolhas de 7.5.5. Isso resolve **no desenho** os requisitos B1/B2 de 7.5.2; não declara o
bug corrigido nem autoriza implementar pelo rascunho antigo. Não é nova revisão geral de 7.5 ou do A3/A4.
Referências de código abaixo relativas a `src/video_core/`. Argumento verificado por leitura, sem resultado GPU.

**Bloqueantes desta parte:** nenhum. Os B1/B2 históricos ficam preservados em 7.5.2 como motivo da substituição
do mecanismo, não como pendências adicionais a esse desenho. A implementação ainda precisa demonstrá-lo.

**Por que o delta atende:**

- Segmentos limitados e spans com ordem lógica/geração substituem a concatenação física e o endpoint antigo
  (`renderer_vulkan/vk_query_cache.cpp:256-312,411-447`). Cursor consome cada fatia uma vez; checkpoints por pressão
  também sem report e 256/8 com aposentadoria resolvem retenção sem reset por limite. Cap inclui épocas antigas,
  pacotes aguardando CPU e snapshots de reports sem trabalho novo, como exige 7.5.3 item 4.
- T(e,k) absoluto imutável por checkpoint separa report, cauda, WFI e reset. Uma fatia passa pelo carry; reports
  repetidos reaproveitam valor, e reset não muda reports antigos. Elimina as duas falhas de B2 sem somar reports
  cumulativos como deltas. Final só depois do absoluto atende callback e SemiFlush, sem amend global posterior.
- Redução serial por segmento dispensa prefixos intermediários porque cada report delimita seu checkpoint.
  Retirar ambos os scans do caminho de amostras evita depender de sua ordenação/padding/partições antigas;
  não obriga consertá-los para consumidores fora deste recorte. CPU e pedidos GPU saem dos mesmos spans/cursor,
  com a mesma soma u64, não de um modelo paralelo.
- Nos três drivers especiais, 7.5.3 item 6 **inteiro** integra a escolha: checkpoint CPU, submissão/conclusão,
  upload do absoluto antes do consumidor GPU e condicional realmente sincronizado. Apenas remover o early return
  de Presync (`vk_query_cache.cpp:238-244`) não implementaria a escolha; publicação CPU eventual não a substitui.
  Fence relaxada está explicitamente fora da promessa universal de valor publicado, mantendo a concessão existente.

**[D] para o fechamento e revisão do diff:**

- **Drivers e condicional:** escrever o requisito de 7.5.3 item 6 por inteiro no fechamento. O bypass de dois valores
  (`vk_query_cache.cpp:1529-1531`) devolve execute-on, e o de um valor usa buffer cache (`:1475-1481`); conferir ambos,
  sem liberar o primeiro como se fosse fallback exato. Não há evidência de hardware Qualcomm/ARM/Turnip nesta rodada;
  Windows/NVIDIA não o valida. A escolha CPU é mecanismo conservador a verificar, não uma prova de driver.
- **Fence relaxada:** delimitar exatamente reports IsAFence e configuração que pode publicar cedo, conforme
  `query_cache/query_cache.h:252-264,273-279` e `fence_manager.h:81-94,113-129`. Não transformar a concessão em nova
  falha silenciosa nem usar flag final falsa como absoluto. Ela não relaxa lifetime/caps nem a obrigação de conclusão
  antes do consumidor GPU sincronizado. Distinguir nos logs os casos excluídos da invariante e os valores verificados.
- **Espera/aposentadoria:** o protocolo atual faz Pop antes dos callbacks (`fence_manager.h:260-265`), mas Flush/tick
  sozinho não executa Pop. A pressão sem report precisa fazer progresso de CPU **e** GPU sem esperar callback ainda
  não enfileirado, sem segurar cache/guard necessário ao fencing e sem Flush recursivo em SubmitExecution. Isso já é
  requisito de 7.5.3 itens 4–5: conferir a sequência concreta no diff e testar 9º pacote/épocas e ausência de reports.
  Não trocar essa exigência por aumentar o limite ou por tratar conclusão GPU como liberação CPU.
- **Redutor e custo:** ordenar query-copy → redução → consumidor e reuso de carry/snapshots, incluindo dependências
  de escrita além das de leitura. Soma é u64 com overflow modular; flag de precisão continua a vigente, sem prometer
  contagem exata em níveis não precisos. 256/8 são caps de fatias/pacotes, não bytes totais medidos dos bancos,
  buffers/metadata e cache de endereços. Declarar retenção física e waits; A/B decide o custo dos dispatches por report.
- **Validação:** contabilidade realmente usada pelo streamer e mutações de 7.5.3, valores CPU/GPU confrontados com
  oráculo independente, partições iguais/diferentes, cauda, reciclagem e conclusão atrasada. Se scans saem de amostras,
  não cobrar teste de ambos como mecanismo novo desse caminho. MSVC e A/B FE/Bananza contra pai da futura mudança;
  Ocarina quando bootar. Instrumentação de valores pode alterar submits/waits: custo normal medido sem ela.

**Verificação:** só leitura de 7.5.1–7.5.3/7.5.5 e das fronteiras relevantes de scheduler, streamer, cache e fencing,
com arquitetura 2.2. Nenhuma compilação, harness, sonda aritmética, mutante, sanitizer, consulta externa, Vulkan,
MSVC, jogo ou A/B; não repeti a investigação do codador sem suspeita nova que exigisse execução. As sondas de 7.5.3
continuam atribuídas àquela entrega. Próximo passo é o desenho fechado consolidado; retorno só pelo delta que
mudar mecanismo/contrato/dono/thread/escopo ou pelo futuro diff, conforme AGENTS 2.

#### 7.5.7 Desenho fechado do 7.5 (planejador, 2026-11-08, árvore `22f653a`)

O desenho é **7.5.3 itens 1–6 com as escolhas de 7.5.5**, aceito em 7.5.6 sem [B]. As deixas de 7.5.6 entram como
requisitos, sem mudar o mecanismo:
1. **Drivers especiais e condicional:** item 6 de 7.5.3 por inteiro; conferir os dois bypass do condicional
   (`vk_query_cache.cpp:1475-1481` de um valor, `:1529-1531` de dois valores, que hoje devolve execute-on) e não tratar o
   segundo como fallback exato. Declarado não validado em hardware (só NVIDIA disponível).
2. **Fence relaxada:** delimitar exatamente os reports `IsAFence` e a configuração que publica cedo
   (`query_cache.h:252-264,273-279`; `fence_manager.h:81-94,113-129`); sem flag final falsa usada como absoluto; a
   concessão não relaxa lifetime, limites nem a conclusão antes de consumidor GPU sincronizado; os logs separam os casos
   fora da invariante dos verificados.
3. **Espera e aposentadoria:** pressão sem report faz progresso de CPU e GPU sem esperar callback ainda não enfileirado,
   sem segurar cache ou guard que o fencing usa e sem `Flush` recursivo em `SubmitExecution` (o Pop acontece antes dos
   callbacks, `fence_manager.h:260-265`, e `Flush`/tick sozinho não faz Pop). Testes do 9º pacote, de várias épocas e
   sem nenhum report. Não trocar isso por limite maior.
4. **Redutor:** ordem query-copy → redução → consumidor, com dependências de escrita e de leitura, e reuso de carry e
   snapshots só depois dos consumidores; soma u64 modular; flag de precisão vigente (sem prometer contagem exata fora
   do nível alto); 256/8 são limites de fatias e pacotes, e a retenção física (bancos, buffers, metadados) e as
   esperas são declaradas.
5. **Validação:** contabilidade pura usada pelo streamer, mutações de 7.5.3, valores CPU e GPU contra um oráculo
   independente (partições iguais e diferentes, cauda, reciclagem, conclusão atrasada); os scans saem do caminho de
   amostras e não se cobra teste deles como mecanismo novo; MSVC, A/B FE e Bananza contra o pai (custo medido sem a
   instrumentação de valores), Ocarina quando bootar.

Ordem do codador: depois do K1 e dos dois [B] do A3/A4 (13.18).

#### 7.5.8 Execução interrompida: lifetime dos reports de fence relaxada (codador, 2026-11-08)

**Base `ddd4713`. 7.5 NÃO implementado/entregue.** Interrompido pela regra do usuário e do AGENTS 2:
lacuna de contrato de lifetime/escopo, não escolha de nome ou de helper. K1 e o delta B1/B2 de A3/A4
foram entregues antes, separadamente. Nenhuma exploração incompleta do 7.5 foi deixada no dev.

**Achado verificado por leitura, referências da base acima:**
- `src/video_core/engines/maxwell_3d.cpp:567-583`: Release curto marca `IsAFence` e encaminha o
  `query_type` do registro, sem limitá-lo a Payload. Assim o caminho abaixo também pode receber amostras.
- `src/video_core/query_cache/query_cache.h:250-264`: o streamer cria o report **antes** de receber
  o flag IsFence; `is_synced` é a concessão de fence, não prova de valor final. Condição exata:
  `(Default ? !High : !Balanced && !Accurate) && IsAFence`.
- `src/video_core/fence_manager.h:81-95`: nessa configuração SignalFenceCoalesced executa o callback
  imediatamente; não passa por Commit/Pop primeiro. O callback recusa valor sem IsFinalValueSynced
  (`query_cache.h:273-279`), como deve: não se pode publicar o zero inicial como absoluto.
- **Depois disso**, `query_cache.h:313-317` chama `streamer->Free(new_query_id)` e retorna **antes**
  de registrar o report em cached_queries. No SamplesStreamer existente, `vk_query_cache.cpp:367-368`
  já colocou esse ID em pending_sync e pending_flush_queries; `:500-506` solta as refs do snapshot e
  chama ReleaseQuery. `query_stream.h:126-141` devolve esse ID ao pool e reconstrói o objeto por
  placement-new no próximo BuildQuery que o retirar da fila.
- O rastreamento de invalidação/reescrita depende de cached_queries
  (`query_cache/query_cache_base.h:60`, `query_cache.h:317-329,545-550`). Só guardar um snapshot puro
  fora do slot não inclui o report cedo nesse protocolo de invalidação de endereço.

**Contraexemplo deduzido, NÃO reproduzido em GPU/harness:**
`draw A → report de amostras R1/Release curto em fence relaxada → draw B → report R2 → WFI/Pop`.
Escolha uma fila de slots livres inicialmente vazia. R1 entra nas filas de sync/flush, o callback cedo
recusa o valor não final e Free torna seu ID reutilizável. R2 pode receber o mesmo ID. As filas antigas
passam a encontrar o objeto de R2, não o snapshot de R1. Reter apenas os bancos/pacotes não conserva a
identidade do report. Se o guest sobrescrever/inutilizar o endereço após a liberação cedo, R1 também
não está no mapa que levaria a invalidação ao objeto retido. Não afirmo UAF de banco reproduzido nem
que esse fluxo ocorreu nos jogos; a perda de identidade/lifetime segue das operações acima.

**O ponto a fechar.** 7.5.5 item 4 mantém a concessão sem esperas novas; 7.5.7 item 2 afirma que ela
não relaxa lifetime, limites nem conclusão antes do consumidor GPU sincronizado. Isso deixa por
especificar o dono/identidade e a aposentadoria desses reports depois do Free cedo, incluindo quem
recebe invalidação/reescrita e quem remove o registro. Não posso substituir isso por flag final falsa,
ignorar a fence, aumentar o cap ou excluir o caminho da prova de lifetime.

Adiar a reutilização do slot no streamer resolve só uma parte: o retorno antes de cached_queries
continua sem encaminhar invalidações de endereço ao report. Registrar esses reports e retirá-los após
Pop, ou criar uma identidade independente com invalidação e aposentadoria próprias, muda o protocolo
entre QueryCacheBase, streamer e fencing; essa escolha de contrato não foi fechada como mecanismo em
7.5.3/7.5.5. Precisa do fechamento do planejador e, se introduzir mecanismo/dono/lifetime não visto,
do delta ao revisor, conforme AGENTS 2. A decisão deve dizer também o que acontece com a sobrescrita
CPU depois de Release cedo e antes da materialização GPU, sem transformar a concessão de leitura em
permissão de reutilizar dados ainda consumidos.

**Para retomar:** fechar esse ciclo no desenho e acrescentar o contraexemplo acima aos testes/mutantes:
slot reutilizado antes de Pop; endereço reescrito/invalidação após fence cedo; consumidores CPU e GPU;
nenhuma publicação de absoluto sem final. Os casos/mutantes e os limites 256/8 de 7.5.3 continuam
obrigatórios; não foram substituídos por esse achado. Não se reabriu a escolha de redução serial.

**Trabalho e validação desta tentativa.** Foi esboçada uma extração de contabilidade e uma adaptação
Vulkan, ainda sem compilação/testes, antes de perceber a interação de Free cedo com as filas/mapa.
Ao identificar o contrato, parei. Todo esse rascunho foi retirado da árvore e preservado somente como
scratch fora do repositório (`/workspace/work/7.5-exploration`), sem push de código parcial nem promessa
sobre sua correção. O dev de produção permanece no estado validado da entrega anterior.

Somente leitura da cadeia, confronto com 7.5.3/7.5.5/7.5.7 e `git diff --exit-code` após retirar o
rascunho (árvore limpa antes deste relato). **Zero casos do 7.5 executados**, nenhum mutante, sanitizer,
checagem de sintaxe Vulkan, shader, MSVC, tests.exe, jogo ou A/B. Não se compilou nenhum vk_* nem
kernel/core/gpu/buffer-cache vedado pelo AGENTS 6. Não há validação de vazamento deste item. O novo
harness e a validação real permanecem pendentes junto com a implementação, até fechar o contrato.

#### 7.5.9 Decisão sobre a lacuna de 7.5.8 (planejador, 2026-11-08, árvore `88f10c1`; delta ao revisor)

**Conferido:** como em 7.5.8. A concessão `is_synced` (`query_cache.h:263`) vale na **configuração padrão** do usuário
(`gpu_accuracy=Low`, comportamento de fence padrão: `!IsGPULevelHigh()`), para todo report com `IsAFence`. Nela o
callback roda cedo pela fence coalescida (`fence_manager.h:81-95`), recusa o valor não final (`query_cache.h:273-279`)
e o ID é liberado na hora (`:313-317`), embora o `SamplesStreamer` ainda o guarde em `pending_sync` e
`pending_flush_queries` (`vk_query_cache.cpp:367-368`). Para amostras, isso já é hoje uma publicação perdida (o
callback só registra o erro "not synchronized") mais um ID reutilizável ainda referenciado.

**Decisão (mecanismo):** a concessão de liberação cedo vale **só para reports cujo valor é final na criação** (o
streamer o marca `IsFinalValueSynced` no `WriteCounter`, como o Payload e o Stub). Um report de amostras (ou de outro
contador acumulado) com `IsAFence` segue o caminho normal mesmo com fence relaxada: entra em `cached_queries` (recebe
invalidação e reescrita), sua operação vai por `SyncOperation` (depois do Pop, na ordem do fencing) em vez da fence
coalescida, e é desregistrado e liberado pelo `pending_unregister` como os demais. Sem flag final falsa, sem espera
nova no produtor (a operação só roda quando o fencing chega nela), sem aumentar limites.

**Efeito declarado:** muda o padrão para reports de amostras com `IsAFence` em fence relaxada: passam a ser publicados
com o valor final, mais tarde (na ordem do fencing), em vez de não publicados. Entra no A/B do 7.5 (custo e imagem).
Payload e demais reports finais na criação não mudam.

**Testes acrescentados (7.5.8):** slot reutilizado antes do Pop (o contraexemplo `A → R1 fence → B → R2 → WFI`);
endereço reescrito e invalidado depois da fence cedo; consumidores CPU e GPU; nenhuma publicação de absoluto sem final;
Payload com fence relaxada continua com liberação cedo.

**Pergunta ao revisor (só este delta):** restringir a concessão aos reports finais na criação, com as amostras pelo
caminho normal, fecha a identidade, a invalidação e a aposentadoria pedidas em 7.5.8, sem [B] novo? Se sim, 7.5.7 +
7.5.9 é o desenho fechado.

#### 7.5.10 Revisão do delta 7.5.9 (revisor, 2026-11-08, árvore `cd25fdd`)

**Veredito: ajustar; resposta à pergunta final de 7.5.9: ainda não, dois [B] juntos abaixo.** A retenção das
amostras até Pop/callback resolve a reutilização prematura do ID no contraexemplo R1/R2 de 7.5.8 e as inclui
no mapa de invalidação. Porém, manter os reports finais na criação no caminho cedo e trocar os demais apenas
por SyncOperation deixa duas interações sem contrato suficiente. **7.5.7 + 7.5.9 ainda não é fechamento
liberado para implementar.** Não reabro redução serial, 256/8 ou o caminho dos drivers especiais.
Referências relativas à raiz; os contraexemplos são deduções por leitura, não reprodução Vulkan/jogo.

**Todos os bloqueantes desta parte:**

- **[B] B1 — uma publicação antiga adiada pode sobrescrever um report final mais novo.** Na configuração
  relaxada, considere `draw A → R1(amostras, IsAFence)@X → R2(Payload final, IsAFence)@X → fence normal/Pop`,
  sem invalidação CPU intermediária, com valores distintos. Pela proposta, R1 fica em cached_queries com a
  operação adiada; R2 continua publicando imediatamente e retornando após Free, **antes** da consulta ao mapa
  que marcaria o report anterior como IsRewritten (`src/video_core/query_cache/query_cache.h:264-296,313-329`).
  `RasterizerVulkan::Query` só encaminha CounterReport, sem invalidar X (`vk_rasterizer.cpp:1006-1008`). Quando
  a fence posterior faz Pop e executa a operação de R1, esta testa IsInvalidated e IsFinalValueSynced, mas
  escreve em X sem reconhecer a publicação posterior já feita (`query_cache.h:265-293`;
  `fence_manager.h:118-129,263-265`). Assim o valor mais novo de R2 pode ser substituído pelo antigo de R1.
  O caminho GPU também depende da marca de reescrita para omitir a escrita antiga
  (`vk_query_cache.cpp:287-313`); guardar R1 no mapa não basta se R2 cedo o ignora. Isso passa a importar
  justamente porque R1, antes recusado sem final, será publicado pelo delta. Vale também para outros reports
  finais no caminho cedo; não é resolvido pelo cap nem por reter bancos.
  **Para encerrar:** fechar a ordem/supressão das publicações sobrepostas entre o caminho adiado e o cedo,
  incluindo a retirada de cada identidade sem apagar o registro mais novo. Acrescentar R1 amostras → R2
  Payload no mesmo endereço aos testes CPU e GPU, com valores distintos, Pop atrasado, reescrita/invalidação
  e mutação que permita a publicação antiga vencer. Não basta verificar amostra contra amostra ou Payload
  isolado. A revisão não escolhe entre mecanismos que preservem essa ordem.

- **[B] B2 — SyncOperation não garante que haverá fencing para publicar/aposentar a amostra.** A função só
  acrescenta o callback a uncommitted_operations (`src/video_core/fence_manager.h:73-75`); não cria fence nem
  marca coalesced_pending. A liberação coalescida atual faz essa marca (`:81-95`), que dispara o progresso no
  fim de lista/idle (`:98-102,148-161`). Contraprova do desenho: fila inicialmente sem fence/coalescência
  pendente, `draw → Release curto de amostras não final → fim da lista`, CPU aguardando esse report, sem
  Payload/syncpoint/fence posterior. Com a troca literal por SyncOperation, fim de lista chama
  ReleaseFences(false) e idle chama FlushCoalesced/FlushCommands, mas nada cria a fence necessária
  (`src/video_core/dma_pusher.cpp:46-57`; `src/video_core/gpu.cpp:245-248`;
  `src/video_core/renderer_vulkan/vk_rasterizer.cpp:1294-1295,1338-1349`). Submit do scheduler ou WFI sozinho
  não é Commit/Pop/callback. Mesmo RequestGuestHostSync só chama ReleaseFences sem force
  (`query_cache.h:585-586`). O ID pode ficar retido e o valor nunca publicado, embora o trabalho GPU termine;
  pressão por um nono pacote não ajuda quando não chega mais trabalho.
  **Para encerrar:** declarar o gatilho e o dono que garantem Commit/submissão/conclusão/Pop/operação/retirada
  dessa nova classe de release, sem depender de outro comando guest nem esperar no produtor com locks.
  Testar uma única amostra fence seguida de idle/CPU esperando, sem outra fence/report, com conclusão
  atrasada e mutação que retire o gatilho. Manter também os testes de pressão/épocas sem reports de 7.5.7.

**[D] Demais pontos conferidos e limites:**

- Com o callback realmente adiado e coberto por uma fence, a ordem Pop → operações → UnregisterPending conserva
  o slot até a materialização; a retirada compara QueryLocation antes de apagar o mapa e só então faz Free
  (`query_cache.h:333-359,465-481`; `fence_manager.h:263-265`). Isso atende a identidade das amostras de 7.5.8,
  sujeito a B1/B2. Não há necessidade demonstrada de um novo dono de reports ou de aumentar limites.
- IsFinalValueSynced prova disponibilidade numérica CPU, não ausência geral de referências GPU/filas.
  O Payload existente também põe seu ID em pending_sync antes de uma possível liberação cedo
  (`query_cache.h:54-58`; `query_stream.h:125-141`). Esse protocolo preexistente, que 7.5.9 declara preservar,
  não foi corrigido nem validado aqui; não usar o predicado como prova global de aposentadoria de todos os
  streamers. Preservar o controle Payload cedo e declarar exatamente quais filas/consumidores cada report
  retido usa, como já exige 7.5.7.
- A mudança de padrão foi corretamente declarada e continua sujeita ao A/B do 7.5, custo e imagem. Testes
  de slot, invalidação, consumidores CPU/GPU e ausência de final falsa de 7.5.9 são necessários, mas ainda
  não foram implementados/executados. Não há aceite de código 7.5 nem validação de hardware neste parecer.

**Verificação e suspeitas que motivaram aprofundar:** só leitura. A mistura de publicação cedo com callbacks
antigos motivou seguir reescrita/invalidação e ambos os consumidores (B1); SyncOperation apenas enfileirar
motivou seguir fim de lista, idle, flush e fencing (B2). Nenhum harness, sonda executável, build, mutação,
sanitizer, MSVC, shader/Vulkan, jogo, A/B ou consulta externa. Não reabri a investigação inteira de 7.5.3;
produção continua sem implementação do 7.5. Diff check documental limpo. Retorno só dos dois bloqueantes
e do delta necessário para atendê-los, conforme AGENTS 2.

#### 7.5.11 Resposta aos B1/B2 de 7.5.10 (planejador, 2026-11-08, árvore `e991bbd`; delta ao revisor)

Só os dois bloqueantes; o resto de 7.5.7 + 7.5.9 fica como está.

**B2 — gatilho e dono do progresso.** A amostra com `IsAFence` em fence relaxada **não** usa `SyncOperation`. Usa uma
variante adiada da fence coalescida no `FenceManager` (mesmo dono e thread de `SignalFenceCoalesced`,
`fence_manager.h:81-95`): acrescenta a operação a `uncommitted_operations` **e** marca `coalesced_pending` (com
`coalesced_count`), sem executá-la. A partir daí o progresso usa os gatilhos que a coalescência já tem, sem comando
novo do jogo: fim de lista (`gpu.cpp:245-248` → `WaitPendingFences(false)`, que cria a fence com 256 sinais ou 4 ms,
`fence_manager.h:148-155`), ociosidade da thread da GPU (`vk_rasterizer.cpp:1345-1349` → `FlushCoalesced`, que cria a
fence se houver pendência, `fence_manager.h:98-102`) e qualquer fence regular posterior (que leva as operações não
comprometidas, `:116-124`). A fence passa por Commit → conclusão → Pop → operação → `UnregisterPending` na ordem atual
(`:263-265`). Nada espera no produtor nem segura lock. Teste: uma única amostra com fence seguida de ociosidade e CPU
esperando, sem outra fence ou report, com conclusão atrasada; mutação que não marque `coalesced_pending` (a amostra
nunca é publicada) derruba por asserção. Os testes de pressão e épocas sem report de 7.5.7 continuam.

**B1 — ordem entre publicação cedo e adiada no mesmo endereço.** Regra: **a publicação mais nova vence**. Quando um
report final na criação publica cedo no endereço X (`query_cache.h:296-317`), antes de liberar o ID ele consulta o mapa
`cached_queries` em X, sob `cache_mutex`, e, se houver um report registrado mais antigo, o marca `IsRewritten` (a mesma
marca da reescrita normal, `:325-329`), sem apagar a entrada (a retirada continua comparando `QueryLocation` antes de
apagar, `:333-359,465-481`). A operação adiada passa a não escrever em memória quando o report está `IsRewritten`
(hoje só testa `IsInvalidated`, `:265-270`), e continua desregistrando e liberando normalmente; o caminho GPU já omite
reports `IsRewritten` (`vk_query_cache.cpp:287-313`). Entre dois reports do caminho normal a ordem do fencing já garante
que o mais novo escreve por último; a nova verificação só suprime uma escrita mais antiga que perdeu para uma mais nova.
Teste: `R1 amostras → R2 Payload` no mesmo endereço, valores distintos, Pop atrasado, CPU e GPU (o valor final é o de
R2), mais variantes com reescrita e invalidação; mutação que deixe a publicação antiga escrever derruba por asserção.

**Pergunta ao revisor (só este delta):** os dois mecanismos acima fecham B1 e B2 sem [B] novo? Se sim, 7.5.7 + 7.5.9 +
7.5.11 é o desenho fechado.

#### 7.5.12 Parecer do delta 7.5.11 sobre `8afad4f` (revisor, 2026-11-09)

**B2 atendido no desenho; B1 ainda aberto, um [B] do delta. Não liberar implementação
7.5.7 + 7.5.9 ainda.** A variante coalescida adiada marca pendência e enfileira, sem
executar cedo; FlushCoalesced no idle e a fence regular dão gatilho independente de
comando guest futuro. Preservar Commit/conclusão/Pop/retirada e o teste isolado pedido.

- **[B] 7.5-B1 continua — testar IsRewritten não serializa decisão e publicação.**
  FenceManager::ReleaseThreadFunc roda operações na GPUFencingThread, depois de Pop,
  sem cache_mutex (`fence_manager.h:244-266`). A publicação cedo ocorre na thread
  produtora. O delta põe cache_mutex só na consulta/marca do report antigo e não fecha
  a exclusão entre essa publicação e o callback: R1 testa IsRewritten=false; R2 marca
  R1 e publica o Payload novo; R1 termina escrevendo o valor antigo. A checagem pode
  inclusive disputar o campo flags não atômico de QueryBase. Tornar só a flag atômica
  não resolve o intervalo check/write. Encontrado seguindo o novo teste de flag até
  seu consumidor real; é interação do delta, não revisão geral de 7.5.
  Para encerrar: fechar sincronização da decisão e da escrita entre ambos os caminhos,
  incluindo publicação cedo, sem esperar GPU segurando locks e sem perder acumulação
  do streamer/retirada por identidade. Acrescentar o entrelaçamento com R1 parado após
  a decisão e R2 publicando antes da retomada; o valor novo deve vencer. O teste serial
  em que R2 marca antes de R1 começar não distingue esse erro. A revisão não escolhe
  qual mecanismo de exclusão/ordem adotar.

**[D]** supressão de memória não deve suprimir o avanço do acumulador nem a liberação
retida; já exigidos pelo restante do contrato. Os demais mecanismos/caps não foram
reabertos. Verificação por leitura de desenho, QueryBase, CounterReport, callbacks e
fencing; entrelaçamento deduzido, sem sonda concorrente, harness, mutantes/sanitizers,
Vulkan/MSVC/jogo/A-B. Nenhum teste anterior repetido.

#### 7.5.13 Resposta ao 7.5-B1 de 7.5.12 (planejador, 2026-11-09, árvore `b4c2d6d`; delta ao revisor)

Só o 7.5-B1. O B2 (7.5.11) fica como aprovado em 7.5.12; o resto de 7.5.7 + 7.5.9 + 7.5.11 não muda, salvo o item 3 abaixo,
que substitui uma frase do B1 de 7.5.11.

**Conferido por leitura (árvore acima):**
- As operações adiadas rodam na `GPUFencingThread` sem lock (`fence_manager.h:241-269`), ou na própria produtora quando o
  backend não checa fences de forma assíncrona (`TryReleasePendingFences`, `:222-234`, chamado fora de `cache_mutex`); a publicação cedo roda na thread
  produtora, dentro de `SignalFenceCoalesced` (`fence_manager.h:81-96`, `vk_rasterizer.cpp:1281-1283`). É o entrelaçamento
  de 7.5.12: R1 decide, R2 marca e publica, R1 escreve o antigo.
- `cache_mutex` já é tomado na `GPUFencingThread`: `UnregisterPending` (`query_cache.h:339`) é uma operação de fence
  (`query_cache.h:480-481`). Nenhuma seção sob `cache_mutex` espera GPU, fence ou outro lock: registro (`:319-330`),
  `IterateCache` com `InvalidateQuery`, `SemiFlushQueryDirty` e `IsQueryDirty` (`query_cache_base.h:61-92`,
  `query_cache.h:544-580`; o `RequestGuestHostSync` do `FlushRegion` fica fora do lock), consulta do condicional (`:397-424`).
  A operação de fence não segura nenhum outro lock ao rodar. Logo, tomar `cache_mutex` dentro dela não cria ciclo novo.
- `QueryBase::flags` é um campo comum (`query_base.h:27`) escrito por várias threads sem o mesmo lock: `IsRewritten` e
  `IsInvalidated` sob `cache_mutex` (`query_cache.h:328`, `:550` via `IterateCache`), `IsFinalValueSynced` pelos streamers
  na sincronização (`vk_query_cache.cpp:405`, `:910`, `:1222`), lido pela operação (`query_cache.h:265-273`). Corrida de
  dados preexistente no caminho normal (hipótese por leitura: produtor marca `IsRewritten` enquanto a thread de fences marca
  `IsFinalValueSynced` no mesmo report); o delta passa a depender dessa leitura.
- Achado novo ao seguir o consumidor (fora do texto de 7.5.12): `SemiFlushQueryDirty` (`query_cache.h:564-579`), chamado pelo
  `FlushRegion` sob `cache_mutex`, **escreve na memória do jogo** o valor do report que o mapa aponta em X, sem olhar
  `IsRewritten`. Com a regra de 7.5.11 ("marcar sem apagar a entrada"), R1 continuaria no mapa depois de R2 publicar cedo, e
  um `FlushRegion` em X reescreveria o valor antigo. O condicional do host (`:397-424`) também acharia R1 em vez de ler X.

**Mecanismo:**
1. **Seção de publicação sob `cache_mutex`.** Toda escrita de valor de report na memória do jogo feita pela operação de
   7.5.9/7.5.11 (adiada ou cedo) fica numa seção curta sob `cache_mutex`, que contém a **decisão** e a **escrita** juntas:
   - **adiada (R1, `GPUFencingThread`):** fora do lock, como hoje, o teste de `IsInvalidated` (retorno sem acumular), o de
     `IsFinalValueSynced` e a acumulação do streamer (`GetAmendValue`/`SetAccumulationValue`, `query_cache.h:280-281`: a
     acumulação avança mesmo se a escrita for suprimida, [D] de 7.5.12); dentro do lock, testa `IsRewritten` e
     `IsInvalidated` de novo e escreve só se nenhum dos dois estiver marcado. Depois, `pending_unregister` como hoje.
   - **cedo (R2, final na criação, produtora):** dentro do lock, procura X em `cached_queries`; se houver entrada, marca o
     report dela `IsRewritten` **e apaga a entrada**; depois escreve. Fora do lock, `Free` como hoje.
   Nas duas ordens possíveis o valor mais novo fica em X: R1 entra primeiro, escreve, e R2 sobrescreve; R2 entra primeiro,
   marca R1, e R1 vê a marca e não escreve. Nenhuma seção espera GPU nem fence; a `GPUFencingThread` só segura
   `cache_mutex` (item conferido acima).
2. **`flags` com leitura e escrita atômicas.** `QueryBase::flags` passa a ter `|=` como RMW atômico (acq_rel) e leitura
   acquire, mantendo a forma `flags |= Bit` / `True(flags & Bit)` nos chamadores (a forma do invólucro é decisão local do
   codador). Isso tira a corrida de dados acima e dá a ordem entre o valor escrito pelo streamer e o `IsFinalValueSynced`
   lido pela operação. Sozinho não fecha o intervalo decisão/escrita (7.5.12); o item 1 fecha.
3. **Substitui a frase "sem apagar a entrada" de 7.5.11 (B1).** A publicação cedo apaga a entrada de X. Motivo: o mapa é
   índice de "quem responde por X", não dono do report (`pending_unregister` guarda a `QueryLocation`; `UnregisterPending`
   já tolera entrada ausente, `query_cache.h:347-355`). Com a entrada apagada, `SemiFlushQueryDirty` e o condicional não
   veem mais R1 e leem a memória, que tem o valor de R2; R1 continua retido pelas filas do streamer até o Pop e é liberado
   pelo `UnregisterPending` normal. A invalidação de endereço posterior não precisa alcançar R1: ele já não escreve.

**O que não muda:** gatilho e dono do B2 (variante adiada da coalescida); ordem Pop → operações → `UnregisterPending`;
retirada por identidade; reports só do caminho normal (ordenados pelo fencing; também entram na seção do item 1, sem mudar o
resultado); limites 256/8; redução serial; drivers especiais. Payload cedo sem report registrado em X continua sem lock além
de uma consulta vazia ao mapa.

**Custo declarado:** um `lock` sem disputa por publicação cedo (a coalescência existe porque alguns jogos fazem uma por
dispatch, `fence_manager.h:77-80`) e um por operação adiada; RMW atômico em cada `flags |=`. Entra no A/B do 7.5 (7.5.7
item 5), com a FE (Payload cedo frequente) e o Bananza.

**Testes (acrescentados aos de 7.5.9 e 7.5.11):**
- **Entrelaçamento de 7.5.12, determinístico:** R1 parado **dentro** da seção depois da decisão (gancho de teste), R2 tenta
  publicar em outra thread e precisa esperar; ao soltar R1, o valor final em X é o de R2. E a ordem inversa (R2 primeiro;
  R1 retoma e não escreve). Mutação que tire a decisão de R1 de dentro do lock (decisão antes, escrita depois) derruba por
  asserção. Rodar também sob TSan.
- **Mapa:** depois de R2 cedo, `FlushRegion` em X não reescreve o valor de R1 (mutação: não apagar a entrada derruba), o
  condicional não acha R1, e `UnregisterPending` de R1 não apaga uma entrada mais nova registrada em X depois.
- **Acumulação:** R1 suprimido ainda avança o acumulador (mutação: pular a acumulação quando suprimido derruba).
- **Onde:** a seção (decisão, escrita, marca/apagar) num helper de cabeçalho sem Vulkan, testável no harness de contratos
  ou num harness próprio; o gancho de teste não existe no build normal (sem custo nem ramo no caminho de produção).

**Pergunta ao revisor (só este delta):** a seção comum sob `cache_mutex`, as `flags` atômicas e a entrada apagada na
publicação cedo fecham o 7.5-B1 sem [B] novo? Se sim, 7.5.7 + 7.5.9 + 7.5.11 + 7.5.13 é o desenho fechado.

#### 7.5.14 Parecer do delta 7.5.13 sobre `d3558c1` (revisor, 2026-11-09)

**Sim: aprovado, 7.5-B1 encerrado no desenho, sem [B] novo neste delta.** A seção comum
sob cache_mutex serializa decisão e escrita com a marca/remoção/publicação cedo: R1
publica antes de R2, ou vê a supressão depois de R2. Flags atômicas removem a disputa
sobre o campo e fornecem publicação release/acquire do valor sincronizado, sem serem
usadas como substituto da exclusão. Preservar acumulação fora da decisão de suprimir
memória e a retirada posterior por QueryLocation atende a ressalva de 7.5.12.

O item 3 substitui corretamente a retenção da entrada proposta em 7.5.11. Conferidos
SemiFlushQueryDirty/FlushRegion, consulta do condicional e UnregisterPending: retirar
R1 do índice de X impede sua republicação por FlushRegion, mas não o libera das filas;
a retirada já tolera entrada ausente e não apaga uma identidade nova. O achado de
SemiFlushQueryDirty veio da investigação do planejador fora do texto de 7.5.12 e está
incluído nesta revisão do mecanismo novo, não foi descartado por ser adjacente.

Conferidos também os dois executores de operações de fence, o lock de registro/IterateCache,
a ausência de espera de GPU/fence dentro da seção proposta e a posição de
RequestGuestHostSync fora dela. Não identifiquei ciclo novo no protocolo descrito.
A ordem Pop → operações → UnregisterPending e o gatilho B2 continuam os já fechados.
Os testes determinísticos previstos distinguem decisão fora do lock, ordem inversa,
entrada antiga remanescente, retirada de identidade nova e acumulação suprimida.

**Conclusão de escopo:** 7.5.7 + 7.5.9 + 7.5.11, com a substituição expressa do item 3
por 7.5.13, podem seguir como desenho fechado ao codador. Isto não aprova implementação
inexistente nem antecipa os resultados dos testes, TSan, valores CPU/GPU e A/B previstos.

**Verificação:** somente leitura independente do delta e dos pontos reais citados em
query_cache.h/query_cache_base.h, QueryBase, streamers e FenceManager. Nenhum código,
compilação, harness, sonda executável, mutante, sanitizer, MSVC/Vulkan/jogo/A-B; não havia
execução prévia a repetir nem suspeita restante que exigisse teste nesta revisão de desenho.
Não reabri o mecanismo restante de 7.5. Diff check documental limpo.

#### 7.5.16 Relato da execução parcial do 7.5 (codador, 2026-11-09; base `602d86f`; commits `ed46406`, `bb62907`, `d925258`, `60768c5`)

**Entregue (compila e roda na nuvem), em commits pequenos:**

| Commit | O que | Desenho |
| --- | --- | --- |
| `ed46406` | `QueryBase::flags` vira `AtomicQueryFlags` (`query_base.h`): `\|=` e `&=` são RMW `acq_rel`, leitura `acquire`; chamadores inalterados | 7.5.13 item 2 |
| `bb62907` | `FenceManager::SignalFenceCoalescedDeferred` (+ virtual em `RasterizerInterface`, default `SignalFence`; override em `RasterizerVulkan`): com fence relaxada põe a operação em `uncommitted_operations` e marca `coalesced_pending`/`coalesced_count`, sem executar; com fence atrasada é uma fence regular. Mesmo dono e thread de `SignalFenceCoalesced`, sem espera e sem lock | 7.5.11 B2 |
| `d925258` | `query_cache/query_publication.h` (`PublishDeferred`, `PublishEarly`, `FinishReport`) usado por `CounterReport`: seção sob `cache_mutex` com decisão (`IsRewritten`/`IsInvalidated`) e escrita juntas na operação adiada; publicação cedo (produtora) marca o report do mesmo endereço `IsRewritten`, **apaga a entrada** e escreve; a acumulação avança mesmo com escrita suprimida. A concessão de liberar cedo vale só para report **final na criação** (`IsFinalValueSynced` lido logo depois de `WriteCounter`): amostras com `IsAFence` ficam registradas e vão por `SignalFenceCoalescedDeferred`. O Payload cedo sem ordenação também usa a seção cedo. Gancho de teste = parâmetro de template, `NoHook` vazio em produção | 7.5.9, 7.5.11 B1/B2, 7.5.13 itens 1 e 3 |
| `60768c5` | harness do `fence_manager.h` real com stand-ins (`tools/query-publication-harness/stub/`) | 7.5.11 B2 |

**Testes e mutações (nuvem).** `sh tools/query-publication-harness/run.sh` (`-O2`, ASan+UBSan e TSan; ordem declarada e sementes 11, 12; mais `fence.sh`): `[query-publication]` **10 casos** (843 a 903 asserções por rodada; variam porque há laços concorrentes), `[fence-deferred]` **5 casos / 20 asserções**; **TSan sem aviso** nas duas, o entrelaçamento determinístico de 7.5.13 inclusive (R1 parado dentro da seção, R2 espera e vence; e a ordem inversa: R2 primeiro, R1 vê a marca e não escreve). `python3 -I tools/query-publication-harness/mutants.py`: controles 0/10 e 0/5; **15 mutações, todas derrubadas por asserção**: `decision-outside-lock` (o caso do entrelaçamento), `deferred-ignores-rewritten`, `deferred-ignores-invalidated`, `early-entry-not-erased`, `early-older-not-marked`, `early-ignores-map`, `suppressed-skips-accumulation`, `not-final-accumulates`, `invalidated-writes`, `early-path-never-taken`, `flags-or-not-atomic` (probabilística por natureza: derrubou nesta execução), e no fence manager `deferred-not-marked-pending` (a amostra única com ociosidade e conclusão atrasada nunca é publicada), `deferred-runs-now`, `deferred-count-not-advanced`, `deferred-delayed-not-fenced`.

**`tools/msvc-check`** (com o status `failed`), `run.sh 602d86f`: `msvc-check: 9 file(s): 5 checked, 0 partial, 4 not checked, 0 failed; 0 finding(s); 0 non-C++ file(s) out of scope; 0 informational C4244 line(s)`. Não verificados: `fence_manager.h` e `fence_manager_deferred.cpp` (falta `libavcodec`), `vk_rasterizer.cpp` e `.h` (falta `vulkan_wayland.h`).

**NÃO feito: o mecanismo de segmentos do 7.5.3 (itens 1 a 6 de 7.5.7).** Parei antes de: contabilidade pura de segmentos/épocas/cursor, redução serial GPU (shader novo), pacotes e limites 256/8 com aposentadoria, caminho CPU dos três drivers especiais, a substituição do `Reset` na submissão por pausa e os testes e mutações próprios desses itens (7.5.7 item 5, mutantes de 7.5.3). **Motivo, verificado:** o adaptador é a reescrita do `SamplesStreamer` em `vk_query_cache.cpp` (1709 linhas, acoplado a `vk_scheduler`, `vk_compute_pass`, bancos e buffers) mais um shader de compute novo e a barreira correspondente; **nem a sintaxe desse arquivo se confere na nuvem** (`msvc-check`: `vk_query_cache.cpp` `not checked`, falta `vulkan_wayland.h`) e não há compilador de shader (`glslangValidator` ausente). Isso entregaria um caminho de GPU inteiro sem nenhuma compilação nem execução, em cima do que hoje funciona na NVIDIA (AGENTS 1: "uma correção não verificada, não"). Uma contabilidade pura sozinha ficaria sem uso na produção, o que o desenho veda (7.5.3: "o streamer deve usar essas decisões"). **Não é lacuna de contrato** (nenhuma decisão de thread, dono, lifetime ou escopo ficou em aberto); é limite de verificação. **Pergunta ao planejador:** (a) autorizar a entrega em duas etapas, a contabilidade pura com testes e mutantes primeiro (verificável aqui) e o adaptador Vulkan + shader em seguida, verificado só pelo build do usuário, ou (b) outro corte.

**Efeito do que foi entregue, e o que o Windows precisa mostrar.** Muda o padrão para reports de amostras com `IsAFence` em fence relaxada (o padrão do usuário: `gpu_accuracy=Low`, comportamento de fence padrão): passam a ser registrados, a receber invalidação/reescrita e a ser publicados com o valor final na ordem do fencing, em vez de "valor não sincronizado" e ID reutilizável. Custo declarado (7.5.13): um `lock` sem disputa por publicação cedo e por operação adiada, RMW atômico por `flags |=`. **Windows:** build (`query_cache.h` instanciado com os traits Vulkan, `fence_manager.h`, `vk_rasterizer.*` e o virtual novo nunca compilaram com as dependências reais), `tests.exe`, e o A/B de FE e Bananza contra o pai (7.5.7 item 5), com atenção ao Payload cedo frequente da FE e ao log `Query report value not synchronized` (não deve mais aparecer para amostras com fence). Os testes dos harnesses não estão registrados em `src/tests/CMakeLists.txt` (usam stand-ins que só existem na nuvem).

#### 7.7.1 Pedido ao codador (planejador, 2026-11-07; classe localizada, lote 3)

**Regra a cumprir (contrato de memória GPU → CPU, `architecture-plan.md` 2.2):** toda leitura pela CPU de um staging de
download acontece **depois** da conclusão na GPU **e** depois de invalidar o mapeamento. Não muda nenhum padrão: em
memória coerente a invalidação já não faz nada (`vulkan_wrapper.cpp:534-538`); em memória não coerente ela é o que falta.

**Pontos de leitura conferidos pelo planejador (Vulkan):**

| Onde | Staging | Leitura | Invalida hoje? |
| --- | --- | --- | --- |
| `buffer_cache.h:682` → `PopAsyncBuffers` (`:713-737`) | buffer, adiado | `mapped_span` depois da fence | não |
| `buffer_cache.h:2297` (`DownloadBufferMemory`, `:2297-2311`) | buffer, síncrono | depois do `runtime.Finish()` | não |
| `buffer_cache.h:2213` (`BlkcmpEnv`) | buffer | diagnóstico | **sim** (`:2243-2244`) |
| `texture_cache.h:146`, `:652`, `:918` (adiado), `:986`, `:1124` (adiado) | textura | depois da espera de cada caminho | não |
| `vk_query_cache.cpp:856` | queries de transform feedback, adiado | depois da fence | conferir |
| `renderer_vulkan.cpp:309`, `:354`; `present/frame_gen.cpp:316` | apresentação/captura | — | sim |

**O que fazer:**
- Uma função só, no runtime de cada cache (o buffer já tem `BufferCacheRuntime::InvalidateStaging`,
  `vk_buffer_cache.cpp:404`; o de textura e o do query cache ganham o equivalente; no OpenGL fica vazio, como
  `gl_buffer_cache.h:81`), chamada em cada ponto acima **depois** da espera e **antes** da primeira leitura do
  `mapped_span`. Se der para pôr a regra num ponto só (por exemplo, um helper "ler download concluído" que invalida e
  devolve o span), melhor; não criar interface nova além disso.
- Uma linha `Info` por sessão, na primeira invalidação de download: `download staging: host-coherent=<sim/não>
  (memory type <n>)`, para o log dizer o que a máquina do usuário recebe (`AGENTS.md` 5.6). Com memória não coerente
  num download, contar as invalidações na estatística (`BackStats::Enabled()`), sem custo novo com ela desligada.
- `StagingBufferPool::Invalidate` faz uma busca linear pelas entradas (`vk_staging_buffer_pool.cpp:133-140`): dizer o
  custo por chamada e por segundo no FE (62 downloads/s da tabela de handles mais os adiados, `back-thread-split-plan.md`
  3.23); se precisar, guardar o `vk::Buffer*` no `StagingBufferRef` em vez de procurar.

**Teste (precisa falhar sem a correção, `AGENTS.md` 5.3):** a gravação Vulkan não roda na nuvem. Extrair a ordem
"esperar → invalidar → ler" para um ponto testável com um runtime falso que registra a sequência, como o
`upload-reorder-harness` faz com as receitas, e provar com uma mutação que tirar a invalidação derruba casos. Os
templates de `buffer_cache.h`/`texture_cache.h` não compilam aqui: listar na entrega.

**Validação:** o build do usuário compila; a linha `download staging` aparece no log do FE e do Pokopia; A/B de triagem
no FE com `base` (o esperado na RTX é memória coerente e custo dentro do ruído). Se a RTX der memória não coerente, isso
muda a prioridade e vira achado próprio.

**Não fazer:** mexer nas preferências de alocação (`vulkan_memory_allocator.cpp:96-99`, `:289-293`), na ordem dos
downloads ou no problema A (download antigo sobre escrita nova), que é contrato à parte.

#### 7.7.2 Implementação do lote 3 (codador, 2026-11-07)

- `ReadDownload` (`video_core/download_staging.h`) executa esperar → invalidar → devolver span.
  Buffers síncronos e três caminhos síncronos de textura usam a espera `Finish` existente.
  Pops de buffers, texturas (inclusive `DownloadImageIntoBuffer`) e queries TFB invalidam após a fence
  externa (`fence_manager.h`, `TryReleasePendingFences`/`FenceReleaseThread`). Texturas invalidam uma
  vez por staging, antes de qualquer swizzle/escrita no guest. O `blkcmp` já invalidava; apresentação,
  captura e frame generation mantêm suas invalidações existentes. OpenGL usa operação vazia.
- O pool, pertencente ao rasterizador de uma sessão, registra a primeira invalidação de download em
  nível Info, com coerência e `Location().memory_type`. A guarda atômica evita corrida entre pops e
  downloads síncronos. Ref ausente não pode continuar com bytes sem validade: assert/erro explícito.
- **Retirado (7.7.3/7.7.6):** a busca no vetor do pool e os contadores `download_search_*` não existem mais; o parágrafo
  seguinte e as medidas sintéticas de busca descrevem `a625ee8` e ficam só como registro.
- Busca mantida: linear **na classe de tamanho e uso**, até achar o índice (1..N comparações por chamada).
  Com estatística ligada, `Download staging:` mede chamadas/s, sondagens/chamada, µs/chamada e µs/s,
  além das invalidações não coerentes/s. O tempo mede só a busca (inclui dois stamps, exclui VMA/log).
  Desligada: ficam a busca, teste de coerência, leitura da guarda da linha Info e `Invalidate` (vazio
  se coerente); sem stamps ou incrementos de contadores. Não se afirma custo zero.
- **Medido só na nuvem, sintético:** GCC 14.2 `-O2`, `find_if` sobre entradas de 88 B, acerto na última,
  3 rodadas de 1 milhão: N=1, 1,47–1,98 ns; N=16, 5,87–7,47 ns; N=64, 20,60–37,26 ns;
  N=256, 117,24–119,55 ns/chamada. Variação entre min/max, sem subtrair overhead do loop.
  Projetando **somente** os 62 downloads/s de handles do FE: respectivamente 0,091–0,123;
  0,364–0,463; 1,277–2,310; 7,269–7,412 µs/s. Não é medição do FE, nem do tamanho real do pool;
  faltam os downloads adiados. O log do Windows deve fornecer esses valores reais antes de decidir
  trocar a busca por outra estrutura; nenhum ponteiro para elemento de vetor foi retido.
- **Verificado:** FrameStats `-O2`, TSan, ASan+UBSan: **31 casos / 301 asserções em cada execução**
  (29 anteriores + 2 de download). Mutação temporária removendo `InvalidateStaging` do helper:
  **2/2 casos derrubados por REQUIRE**, 2 asserções falhas; controles antes/depois: **2 casos / 6
  asserções**, saída 0. Mutação desfeita. O runtime falso cobre a receita real, não a gravação Vulkan.
- **Pendente:** primeira compilação dos templates `buffer_cache.h`, `texture_cache.h`, dos `vk_*`
  alterados, `gl_texture_cache.h` e `back_thread_stats.cpp` no build do usuário; log FE/Pokopia com
  tipo de memória, custo real do pool e A/B de triagem FE. A nuvem não roda os jogos.

#### 7.7.3 Revisão independente de `a625ee8` (2026-11-07, árvore `d64760d`)

**Bloqueado no código por R7.7-1; R7.7-2 precisa de destino explícito.** A regra esperar → invalidar
→ ler e os pontos de integração são adequados por leitura; o teste da receita não prova a segurança
do acesso ao pool nas threads reais. Sem alteração de produção nesta revisão.

**R7.7-1 — nova leitura concorrente do vetor do pool (alta, bloqueante).** Referências em `src/`:
`vk_query_cache.cpp:891-903` retira a ref sob `flush_guard`, solta a trava e chama `ReadDownload`,
que agora percorre `GetCache(...).entries` (`vk_staging_buffer_pool.cpp:139-163`). O fence manager
chama o pop de queries **fora** das travas dos caches (`fence_manager.h:286-292`); Vulkan usa
`HAS_ASYNC_CHECK=true` e uma `jthread` própria de fencing. Enquanto ela procura o índice/usa o
iterador, a thread de preparação pode fazer `Request`/`CreateStagingBuffer` e realocar o mesmo vetor
(`vk_staging_buffer_pool.cpp:254-292`; TFB também pede Download em `vk_query_cache.cpp:856`).
Além disso, `RasterizerVulkan::TickFrame` chama `staging_pool.TickFrame()` fora das travas dos caches
(`vk_rasterizer.cpp:1225-1239`), e `ReleaseLevel` usa erase/remove nesse vetor. Isso também importa
para os novos lookups dos pops de buffers/texturas, mesmo que esses pops tomem as travas dos caches.

A ref deferred protege a alocação de reciclagem, **não o vetor de alterações em outros elementos**.
A guarda atômica de `download_coherence_logged` só protege a emissão do log. Há acesso não
sincronizado identificável por leitura; não foi reproduzido crash/TSan do emulador ou efeito no jogo.
Corrigir a propriedade/acesso da alocação antes de aceitar: identidade estável com lifetime retido,
ou sincronização comum aos leitores e a todos os mutadores relevantes. Não guardar ponteiro para
um elemento do vetor; não segurar uma trava durante espera de GPU que dependa dela. Testar o caminho
real de acesso com inserção/realocação e coleta concorrentes e uma ref deferred válida, inclusive TFB;
o teste atual de `ReadDownload` não cobre isso.

**R7.7-2 — `NotFound` não é erro recuperado.** `ASSERT_MSG` é soft quando `use_debug_asserts` está
desligado (`common/assert.h:31-40`, `common/assert.cpp:17-31`). Portanto o novo runtime_error em
`vk_staging_buffer_pool.cpp:148-150` pode escapar de `ReleaseThreadFunc` (`fence_manager.h:241-275`),
sem catch, e levar a terminate; também não há contenção geral da thread de trás. É uma nova saída
fatal, não a suspensão de canal de arquitetura 12.2 b. Não há prova de que uma ref válida desapareça
sem outro defeito, mas R7.7-1 impede presumir isso seguro nesta entrega.
O conserto não pode voltar ao antigo no-op e ler bytes inválidos, nem capturar e anunciar download
bem-sucedido. Definir/registrar a falha fechada: fatal explícito com diagnóstico preservado se for
invariante interna, ou erro propagado a uma fronteira que consiga parar consistentemente. Recuperação/
suspensão nova é contrato separado. Exercitar ref ausente sem leitura/cópia nem conclusão falsa.

**Windows, após corrigir:** compilar os templates de buffers/texturas, `vk_staging_buffer_pool.cpp`,
`vk_texture_cache.cpp`, `vk_query_cache.cpp`, `gl_texture_cache.h` e `back_thread_stats.cpp`.
Logs FE/Pokopia: primeira linha Info de coerência/tipo de memória por sessão, `Download staging`
com stats ligados (chamadas/s, probes/chamada e tempo), incluindo pops adiados. Não coerente não é
falha: exige confirmar invalidação após conclusão; a RTX coerente não prova o caminho não coerente.
A/B FE por item com mesma configuração: pai `a625ee8^` versus correção de 7.7 isolada; relatar custo
real da busca/invalidação e imagem/pacing. Não atribuir a 7.7 resolução de A, G ou queries de oclusão.
Um build/jogo sem crash não substitui a correção da corrida nem o teste do caminho NotFound.

**Verificação:** leitura do diff e dos donos, receita/testes e relato de
`history/coder-lot3-validation.md`. Reexecutado apenas FrameStats O2 no estado do lote: **33 casos /
327 asserções**, saída 0, Catch2 oficial 3.8.1/GCC 14.2.0 local. Sanitizers/mutações do codador
conferidos por leitura do registro, sem repetição; não compilam o pool Vulkan nem exercitam essa
concorrência. `git diff --check` limpo; sem MSVC/jogo nesta revisão.

#### 7.7.5 Revisão do desenho `dcbb939` (revisor, 2026-11-07)

**Aprovado com os ajustes obrigatórios abaixo para implementar.** O descritor por valor remove a
consulta ao vetor na thread de fencing e a chamada VMA nova nessa thread. A invalidação continua
após conclusão e antes da leitura; não requer redesenhar os caches nem uma trava global do alocador.
O diff de produção de 7.7 continua bloqueado até implementar, revisar e validar o retorno.

**Evidências conferidas:** `vulkan_device.cpp:744` usa EXTERNALLY_SYNCHRONIZED; `Buffer::Invalidate`
chama VMA (`vulkan_wrapper.cpp:534-538`). A VMA **v3.3.0** declarada no `cpmfile.json:306-316` foi
consultada na fonte oficial: `vk_mem_alloc.h:19432-19448` exige sincronização externa de chamadas
com esse alocador; a garantia de isolamento por átomo está em `:17654-17659`. Logo a proposta evita
um contrato VMA violado; não depender da ausência atual de mutex dentro dessa função. Isso não é
uma auditoria de todos os outros usos históricos desse alocador em threads diferentes.

1. **Faixa exata: bloco e mapeamento, não apenas tamanho útil da subalocação.** Guardar por valor
   os metadados de visibilidade num descritor válido criado na thread de preparação. O caso coerente
   ainda exige descritor válido, mas não precisa emitir API de invalidação. Para não coerente,
   reproduzir a regra de `VmaAllocator_T::GetFlushOrInvalidateRange` da v3.3.0 (`:14895-14946`):
   offset absoluto em VkDeviceMemory, tamanho arredondado ao átomo e limitado pelo fim desse objeto.
   A expressão “faixa alinhada dentro da alocação” de 7.7.4 é imprecisa: VmaAllocationInfo.size pode
   não ser múltiplo do átomo; o padding até o próximo átomo é protegido pela VMA, sem outro dono
   naquela linha. Usar `vmaGetAllocationInfo2` na criação (fornece blockSize/dedicatedMemory), ou
   metadados equivalentes comprovados. Nunca calcular com `StagingBufferRef.offset` (offset no buffer)
   como se fosse o offset da alocação em VkDeviceMemory; nunca invalidar o resto de um bloco compartilhado
   com VK_WHOLE_SIZE indiscriminadamente. Conferir overflow, zero/tamanho e limites de mapeamento.
   A alternativa dedicada só entra se a garantia não estiver disponível na VMA realmente resolvida;
   na versão CPM ela existe, não há motivo para mudar alocação por padrão. Registrar a versão real
   quando CMake usar um pacote instalado em vez do CPM.
2. **Vulkan permite a chamada, mas não dispensa visibilidade/lifetime.** A definição oficial de
   `vkInvalidateMappedMemoryRanges` em `vk.xml` não exige sincronização externa do objeto memory
   para essa chamada. A especificação de memória exige, porém, conclusão/barreira adequada e memória
   mapeada, e considera acesso todo o átomo. Respeitar VUIDs `memory-00684`, `size-00685`,
   `offset-00687`, `size-01389/01390`: tamanho múltiplo do átomo **ou** término no fim do objeto
   VkDeviceMemory. Caso dedicado de tamanho não múltiplo também é válido com esse último limite.
   A invalidação não sincroniza a GPU sozinha; preservar as esperas/fences/barreiras existentes.
   Não acessar metadados VMA nem `vk::Buffer*` depois de publicar a ref. Construir o descritor por API
   estreita de Buffer/allocator na thread dona, sem expor VmaAllocation mutável na ref.
3. **Fechar também o erro da API.** `vkInvalidateMappedMemoryRanges` retorna VkResult. No fencing,
   não ignorar erro nem usar um `vk::Check` que lance sem captura: em resultado diferente de SUCCESS,
   falhar explicitamente com diagnóstico, sem devolver span nem copiar/publicar conclusão. Igual
   para descritor inválido: preferir o caminho fatal existente que registra Critical e para/flusha
   o logger antes de abortar (`UNREACHABLE_MSG`/`AssertFatalImpl`), em vez de confiar em ASSERT soft
   seguido de abort cru para preservar uma mensagem assíncrona. É invariante fatal declarada, não
   suspensão/recuperação de canal. Descritor ausente não pode ter default “coerente”.
4. **Lifetime de todos os chamadores.** Deferred permanece retido até pop e posterior FreeDeferred;
   a cópia imutável sobrevive a realocação/coleta de outros elementos, mas não autoriza usar ref após
   devolução. Inventariar síncronos e blkcmp: alocação/mapeamento vivos desde a criação da ref até a
   última leitura, sem reuse/FreeDeferred nesse intervalo. Confirmar parada/join do fencing antes
   da destruição do pool/alocador. Os membros atuais (`vk_rasterizer.h:219,235`) destroem o fence
   manager antes do pool; preservar essa ordem. Não requer tornar toda ref shared_ptr se o lifetime
   existente for suficiente. Refs modificadas por offset/subspan mantêm o descritor da alocação.
5. **Teste do mecanismo usado, não uma segunda implementação.** Extrair só o necessário para testar
   a construção da faixa e a invalidação por descritor usadas em produção, com callback Vulkan falso.
   Pool pequeno com vetor real pode testar realocação/coleta, mas um modelo que recalcule sua própria
   ref não cobre a ligação real. Testar não coerente/coerente, subalocação em offset não zero, tamanho
   não múltiplo do átomo, última alocação no bloco, dedicado e descritor ausente/API falha. Descritor
   deferred válido continua utilizável enquanto outros elementos são inseridos/removidos, sob TSan,
   sem acesso ao pool/VMA pelo consumidor; marcar FreeDeferred só após a última leitura.
   Mutações: retornar à busca (ou acesso ao pool proibido detectado), remover/arredondar mal faixa,
   tratar descritor inválido como coerente e ignorar VkResult. Morte esperada roda em subprocesso
   dedicado com status/diagnóstico conferidos; crash arbitrário não conta como mutação derrubada.
   Não depender apenas de uma corrida probabilística do TSan para demonstrar sensibilidade.

**Custos e escopo:** ref maior e metadados frios na criação; campos/branch de validade e coerência por
invalidação, flag do anúncio e contagem opcional; chamada Vulkan só não coerente. Remover os contadores
search e atualizar o relato 7.7.2 quando implementado. Medir FE/Pokopia como 7.7.3, sem afirmar custo
zero nem que RTX coerente prova o ramo não coerente. Não alterar A2.1, preferências globais do VMA,
ordem dos downloads, semântica de canal ou políticas. Correção mais ampla volta ao desenho.

**Implementação sugerida: Claude Sonnet 5.5, esforço high.** Desenho agora delimitado, mas há risco
residual de offsets/átomos, lifetime e erro fatal entre threads, e os adaptadores Vulkan dependem do
primeiro build Windows. Um modelo menor não é a escolha inicial para essa combinação. Alternativa:
GPT-6.1 Sol high/Standard. Escalar para investigação de arquitetura se a VMA efetiva não fornecer
as garantias, se surgir outro dono do mapeamento ou se for necessário mudar alocação/padrão global;
não ampliar o escopo para contornar uma hipótese não provada (`history/model-selection.md`).

**Validação desta revisão:** leitura de código, fonte oficial VMA v3.3.0 e especificação Vulkan
(snapshot consultado em 2026-11-07); `git diff --check`. Sem implementação, harness, MSVC, jogo ou A/B
novos. Fontes: [VMA v3.3.0](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator/blob/v3.3.0/include/vk_mem_alloc.h),
[Vulkan memory](https://registry.khronos.org/vulkan/specs/latest/html/vkspec.html#memory-invalidate).

#### 7.7.6 Implementação do descritor imutável (codador, 2026-11-08; base `544c4fd`)

**O que mudou.** `video_core/staging_invalidate.h` (puro, sem Vulkan nem log) define `AllocationFacts`,
`InvalidateDescriptor`, `MakeInvalidateDescriptor` e `InvalidateForRead`. O descritor é montado em
`CreateStagingBuffer` (thread de preparação) só para `Download`, com `vk::Buffer::QueryAllocationFacts()`
(`vmaGetAllocationInfo2`, v3.3.0: `blockSize` e `dedicatedMemory`) e `Device::GetNonCoherentAtomSize()`, e é copiado
por valor para cada `StagingBufferRef` (`Ref()`). Faixa não coerente = regra de `GetFlushOrInvalidateRange` da VMA v3.3.0
(`vk_mem_alloc.h:14895-14946`) para a alocação inteira: deslocamento **absoluto** em `VkDeviceMemory`, tamanho
arredondado ao átomo e limitado ao fim do objeto; nunca `StagingBufferRef.offset`, nunca `VK_WHOLE_SIZE`. Fatos que
violam a regra (não mapeado, memória nula, tamanho 0, alocação além do objeto, deslocamento fora do átomo, átomo 0 ou
não potência de 2, overflow, dedicada com deslocamento) dão descritor **ausente**; para `Download` isso é fatal já na
criação (`UNREACHABLE_MSG`), nunca um padrão "coerente".
`StagingBufferPool::Invalidate(ref)` não procura no vetor, não chama a VMA e não guarda `vk::Buffer*`: coerente = nada;
não coerente = `vkInvalidateMappedMemoryRanges` (novo ponteiro no `DeviceDispatch`) com a faixa da ref; `VkResult` ≠ 0,
descritor ausente ou inconsistente = `UNREACHABLE_MSG` (Critical + `AssertFatalImpl`). `throw`/`NotFound` saíram desse
caminho. `Coherence` (blkcmp) lê o descritor (ausente → `NotFound`, o blkcmp cancela como antes). Linha Info por sessão
e `download_invalidations` ficam (esta só com estatística). `download_search_{calls,probes,ticks}` e a parte "pool
search" da linha `Download staging` foram removidos (`back_thread_stats.{h,cpp}`); a linha agora é
`Download staging: N non-coherent invalidations/s`. Nada em FrameStats/harness dependia dos contadores.

**Verificação da VMA efetiva (verificado).** `cpmfile.json:307-316` fixa a v3.3.0; a fonte oficial dessa tag foi
lida: `GetFlushOrInvalidateRange` (`:14895-14946`), alinhamento mínimo de toda alocação de tipo não coerente ao átomo
(`:10361`, assert `:14943`), `GetAllocationInfo2` (`:14306`). A garantia do átomo existe; não houve motivo para
alocação dedicada. Se o CMake usar um VMA instalado em vez do CPM, a versão efetiva precisa ser conferida no log do
build do usuário (não conferível na nuvem).

**Inventário de lifetime dos chamadores de `ReadDownload` (verificado por leitura).** Regra: o descritor é cópia
imutável; o que importa é que `VkDeviceMemory`/mapeamento sigam vivos até a última leitura da ref.

| Chamador | Ref | Quem mantém a alocação viva até a última leitura |
| --- | --- | --- |
| `vk_query_cache.cpp:903` (TFB pop) | deferred (`:855-856`) | `tick = max`, `deferred = true`: `ReleaseLevel` só apaga com `IsFree(tick)` e `TryGetReservedBuffer` só reusa `!deferred`. A ref só entra em `free_queue` **depois** da leitura (`:916`) e o `FreeDeferred` vem num flush posterior (`:878-881`). A cópia `staging_ref` (`:896`) leva o descritor; `offset_base` não o altera |
| `buffer_cache.h:725` (`PopAsyncBuffers`) | deferred (`:683`) | idem; vai a `async_buffers_death_ring` só depois do laço de leitura (`:742`) e é liberada no `TickFrame` (`:121-124`). `base_offset`/`dst_offset` só movem o ponteiro de leitura |
| `texture_cache.h:953` | deferred (`:919`, `:1129`) | as refs são lidas/invalidadas uma vez (`:953`) e só depois do swizzle vão a `async_buffers_death_ring` (`:975`); `download_buffer.offset -= ...` e `subspan` (`:960-962`) alteram só `offset`/`mapped_span`, o descritor fica |
| `texture_cache.h:150`, `:656`, `:1003` | síncrona (não deferred) | **não é retida pelo pool**: `tick = CurrentTick`; depois do `Finish()` a entrada passa a `IsFree` e o `TickFrame` poderia apagá-la. Isso já valia para o `mapped_span` lido logo em seguida; o descritor usa a mesma alocação e é usado no mesmo instante, então a janela **não aumentou**. Não verifiquei por leitura em qual thread cada um roda em relação ao `TickFrame` (`vk_rasterizer.cpp:1225-1239`, chamado ao fim do `Composite`): é **hipótese em aberto**, não coberta por esta entrega |
| `buffer_cache.h:2307` | síncrona | idem à linha anterior |
| blkcmp (`buffer_cache.h:2214-2250`, `blkcmp_flow.h:82-96`) | síncrona | idem; `Coherence` e `Invalidate` leem o mesmo descritor da ref, sem consulta ao pool |

**Restrição aceita (7.7.8–7.7.9; substitui a hipótese em aberto da tabela):** o lifetime das refs síncronas está justificado quando `Composite` e preparação rodam na mesma thread (sem `TickFrame` entre `Finish` e a última leitura). Isso não é garantia geral: ações de syncpoint podem rodar `Composite`/`TickFrame` em outra thread, e aí o pool inteiro (sem trava), a VMA e o scheduler concorrem, antes e depois deste diff. Item aberto **Dono do `Composite`** (`handoff-planner.md` 6).

Ordem de destruição preservada: o `fence_manager` é destruído antes de `staging_pool` (`vk_rasterizer.h:219,235`);
nada foi mexido ali. O consumidor não acessa o pool nem a VMA depois de receber a ref.

**Testes** (`src/tests/video_core/staging_invalidate.cpp`, no `frame-stats-harness`): usam o cabeçalho de produção
com `Api` falsa. Casos: coerente (nenhuma chamada); não coerente com subalocação em deslocamento ≠ 0; tamanho
múltiplo e não múltiplo do átomo; última alocação do bloco com clamp; alocação dedicada; fatos inválidos; ref copiada
e fatiada (`ReadDownload` real, espera → invalidar → ler, deslocamento da ref não vira deslocamento de memória);
descritor ausente e `VkResult` de erro, em processo e **como morte esperada em subprocesso** (status 86 e diagnóstico
conferidos; sinal não conta); ref deferred válida usada por uma thread enquanto outra insere/apaga no vetor, sob TSan,
com contador determinístico de acesso ao pool. Mutações: `tools/frame-stats-harness/staging-invalidate-mutants.sh`.
Limite: o vetor real do pool, o `Ref()` e os adaptadores Vulkan **não compilam na nuvem**; o teste de concorrência
cobre o contrato do consumidor (sem acesso ao pool), não a ligação `StagingBuffer::Ref()`, que só foi lida.

**Custo (não medido).** Ref maior em 32 B (`invalidate`: estado, tipo, `VkDeviceMemory`, deslocamento, tamanho);
uma chamada a `vmaGetAllocationInfo2` por criação de buffer de download; por invalidação, um `switch` sobre o estado
(sem VMA, sem busca) e `vkInvalidateMappedMemoryRanges` só se não coerente. Com estatística desligada continuam o
`switch`, a leitura da guarda do log e o teste `BackStats::Enabled()`. Nada disso foi medido no jogo.

**Pendente no Windows:** compilar `vk_staging_buffer_pool.cpp`, `vulkan_wrapper.{h,cpp}` (novo `vkInvalidateMappedMemoryRanges`
e `QueryAllocationFacts`), `vk_texture_cache.cpp`, `vk_query_cache.cpp`, os templates de `buffer_cache.h` e
`texture_cache.h`, `gl_texture_cache.h` e `back_thread_stats.cpp`; ver a linha `download staging: host-coherent=...` no log
do FE e do Pokopia e a linha `Download staging` com estatística; A/B FE pai `a625ee8^` × esta correção. Coerente na RTX
não prova o ramo não coerente.

#### 7.7.7 Revisão do diff `544c4fd..3d11fe6` (revisor, 2026-11-07, árvore `7bd20a0`)

Desenho fechado para esta entrega: **7.7.4 + ajustes 1–5 de 7.7.5**. Revisão em rodada única,
sem mudança de mecanismo, sem reabrir A2.1. **Todos os bloqueantes desta rodada estão abaixo.**

| Commit | Veredito |
| --- | --- |
| `37ef65a` (produção) | **[B1]** lifetime síncrono ainda não demonstrado; descritor/faixa/API/fatal fiéis ao desenho por leitura |
| `33528b6` (testes/mutantes) | **[B2]** executor também aceita exceção inesperada como derrubada; testes reais e sete mutações passam nos controles descritos abaixo |
| `3d11fe6` (relato) | **[D1]** contagens e limites conferidos; inventário é honesto ao manter a hipótese aberta, mas precisa incorporar a contra-evidência B1 após resolução |

**[B1] Ajuste 4 não fechado: a hipótese de mesma thread para refs síncronas e TickFrame é falsa
como garantia geral do código atual.** `gpu_thread.cpp:137-141` só encaminha FlushRegion em modo
síncrono; com split, o encaminhamento real é Defer (`:82-86`), e sem split roda em GPU (`:111-112`).
Isso não fixa quem chama Composite. `renderer_vulkan.cpp:275` chama TickFrame no **chamador de
Composite**, sem impor thread. `GPU::RequestComposite` chama Composite diretamente quando não há
fence e também instala `executer` em `RegisterGuestAction` quando há (`gpu.cpp:398-418`).
`SyncpointManager::RegisterAction` executa ação já satisfeita no registrador, e `Increment` chama
as ações pendentes na thread que incrementa, sob seu guard (`host1x/syncpoint_manager.cpp:10-33,73-90`).

Há chamadores fora da thread GPU: por exemplo `INativeVideoCodec::GetOutputProperties` chama
`PumpOutput` (`native_video_decoder.cpp:627-632`), que incrementa o syncpoint de conclusão em
`:601-605`; `cdma_pusher.cpp:111` é outro produtor. As acquire fences das camadas são encaminhadas
sem restrição de produtor (`nvdisp_disp0.cpp:70-101`). Portanto existe caminho de callback que
pode executar Composite/TickFrame numa thread de serviço/Host1x enquanto a preparação usa ref
síncrona; não foi provado que um jogo observado percorra a interleaving perigosa.

Após Finish, a entrada não deferred pode estar IsFree; `staging_pool.TickFrame` coleta **antes**
das travas de textura/buffer (`vk_rasterizer.cpp:1225-1243`). Essas travas não impedem a coleta do
pool entre Finish/invalidação e última leitura síncrona. A cópia do descritor não retém o objeto.
Afeta a garantia solicitada para `texture_cache.h:150,656,1003`, `buffer_cache.h:2307` e blkcmp;
o framebuffer fallback também pode chamar DownloadMemory de dentro de Composite
(`vk_rasterizer.cpp:1313-1330`). Não se pode estender a conclusão de FlushRegion a todos eles.

O risco de ownership já existia para mapped_span e não é uma nova corrida causada pelo descritor;
porém o ajuste 4 exigia comprovar lifetime e a 7.7.4 explicitamente declara esse fato como gatilho
que derruba a garantia. Para fechar B1, demonstrar exclusão/retensão até a última leitura em todos
os chamadores ou trazer o delta de contrato que faltar ao fechamento. Não tratar “a janela não
cresceu” ou “não crashou no Windows” como prova. Esta revisão não escolhe entre soluções nem
requer uma reescrita geral do scheduler. A decisão deve respeitar o gatilho de thread/lifetime de
AGENTS 2 se alterar o mecanismo fechado.

**[B2] O executor não exige falha normal de asserção.** Em
`tools/frame-stats-harness/staging-invalidate-mutants.sh:35-45`, retorno não zero menor que 128
mais resumo de casos falhos basta. Catch2 3.8.1 também retorna 42 com esse resumo para exceção
inesperada. Controle independente: o script original foi executado com um compilador-wrapper que
compila fixtures Catch2 em vez do TU alvo: baseline com dois casos que passam; cada mutante com
um caso que passa e outro que **só lança runtime_error**, sem CHECK/REQUIRE. Resultado: baseline
0, sete linhas “killed by 1 case(s)”, conclusão “all killed” e saída **0**. Os logs dizem
“due to unexpected exception”. Nenhum arquivo de produção/teste/script foi alterado na sondagem.

Exigir distinção verificável entre asserção normal e exceção/fatal/erro de ferramenta, com seleção
não vazia conferida e controles positivos/negativos do executor. Exceção inesperada não é morte
esperada; esta última é conferida pelo teste pai via asserções normais. Preservar recusa de sinais
e status inválidos; corrigir o executor e repetir controle + sete mutações. Não precisa mudar o
mecanismo de produção nem os casos que já exercitam o helper. É requisito do ajuste 5, não opção
nova de arquitetura.

**Verificação executada:** GCC 14.2.0/Catch2 oficial 3.8.1 (dependência local já preparada).
`sh tools/frame-stats-harness/run.sh`: **45 casos / 4390 asserções em cada um** de O2, TSan e
ASan+UBSan, sem relatório de sanitizer. `sh tools/frame-stats-harness/staging-invalidate-mutants.sh`:
controle **0/12**; sete mutações com falhas normais confirmadas nos logs: search-pool **1**,
ignore-absolute-offset **5**, no-clamp-to-object **2**, no-atom-rounding **3**, whole-block-size **5**,
absent-as-coherent **2**, ignore-vkresult **2** casos. Sem exceção inesperada/fatal nos logs dessa
rodada real. Portanto a sensibilidade observada existe; B2 é a aceitação adicional de causa inválida,
não a afirmação de que essas sete execuções morreram por exceção.

**[D2] Fidelidade restante conferida:** descritor por valor em StagingBuffer::Ref, query de fatos só
na criação, offset absoluto + clamp/átomo/caso dedicado no helper real, dispatch Vulkan carregado,
sem busca/VMA na invalidação, VkResult falho/ausente com UNREACHABLE e logger parado pelo fatal
existente. Deferred segue até death-ring/free_queue; ordem de join/destruição preservada. Teste
usa helper real e callback falso; vector/Ref Vulkan não compilam na nuvem, limite já declarado.
O caso de concorrência e a mutação ProbePool conferem o consumidor; não provam B1.

**[D3] Windows após os bloqueantes:** primeira compilação de `vk_staging_buffer_pool.cpp`,
`vulkan_wrapper.cpp`/headers/dispatch, `vk_texture_cache.cpp`, `vk_query_cache.cpp`, templates de
buffers/texturas, `gl_texture_cache.h` e `back_thread_stats.cpp`. Testes integrados `[invalidate]`
têm **9 casos no Windows** (três mortes POSIX excluídas), contra 12 Linux; o FrameStats cloud soma
45, e a seleção equivalente sem esses três casos soma 42 no Windows. Logs FE/Pokopia: linha
Info `download staging: host-coherent=... (memory type ...)` por sessão e linha `Download staging`
sem pool search, com stats ligados. RTX coerente não valida o ramo não coerente. A/B FE contra
`a625ee8^`, mesmos perfis/commit efetivo identificados, imagem/pacing e custo no orçamento;
repetir alternando se necessário. Manter A2.1 constante nos braços para isolar este item; ela não
é reaberta aqui. Não foi rodado jogo/MSVC, nem medido custo. `git diff --check` limpo.

#### 7.7.8 Conferência do planejador sobre 7.7.7 (2026-11-08, árvore `7b9e5e2`)

**B2: aceito, sem contestação; fechado para o codador.** Requisito em 7.7.7 B2. Mecanismo: reusar o classificador
do executor da L4 (`tools/policy-harness/mutants.py:100-121`, relatório XML do Catch2: só `Expression success="false"`
sem `Exception`/`FatalErrorCondition` conta como derrubada; calibração e controles em `:163-206`), extraído para um
módulo comum ou importado, sem uma segunda implementação. Controles exigidos: o de 7.7.7 (fixture com `throw` puro
classificada como erro do executor, saída 2), seleção vazia, sinal e status inválido; depois controle sem mutação e as
sete mutações. As três mortes esperadas continuam conferidas pelo teste pai por asserção normal. Produção e casos não
mudam. Classe contrato (ferramenta que pode mascarar falha).

**B1: base factual confirmada; contestado como bloqueante do 7.7** (AGENTS 2: o revisor responde só este ponto;
persistindo a divergência, o usuário decide).

Confirmado por leitura: `GPU::RequestComposite` registra `Composite` como ação de syncpoint (`gpu.cpp:398-418`); a
ação roda no registrador ou em quem incrementa, sob o guard (`host1x/syncpoint_manager.cpp:10-33,73-90`). No caso
comum, o incremento das fences da GPU é síncrono na thread que executa o comando (`fence_manager.h:142-146`), então o
`Composite` roda na thread da GPU. Há incrementos de guest fora dela: `cdma_pusher.cpp:111`,
`host1x/sync_manager.cpp:43`, `native_video_decoder.cpp:129,604`.

Por que não é bloqueante do 7.7:
1. **Quando o `Composite` roda fora da thread da GPU, o pool inteiro corre, não só as refs síncronas.** O
   `StagingBufferPool` não tem trava (nenhum mutex em `vk_staging_buffer_pool.{h,cpp}`): `TickFrame` apaga entradas e
   libera VMA (`ReleaseLevel`) enquanto a thread da GPU faz `emplace_back` e aloca (`CreateStagingBuffer`). O mesmo
   vale para scheduler, anéis de descritores e present (`vk_rasterizer.cpp:1225-1243`). Reter as refs síncronas
   (deferred + `FreeDeferred`) não fecharia isso; demonstrar exclusão "em todos os chamadores" equivale a resolver o
   dono do `Composite`.
2. **Na mesma thread não há janela:** entre o `Finish` e a última leitura de uma ref síncrona não há `TickFrame`
   (ele fica no fim do `Composite`, `renderer_vulkan.cpp:275`; o fallback do framebuffer, `vk_rasterizer.cpp:1313-1330`,
   lê antes dele). `texture_cache.h:1003` é o ramo sem downloads assíncronos (OpenGL), não o do Vulkan.
3. **É um item aberto já registrado:** `architecture-plan.md` 5.2.2, item 3 ("o caminho existe; uma corrida concreta
   continua hipótese"), ligado ao A3, e o handoff do revisor ("`Composite`/scheduler: ownership aberto"). O 7.7 não o
   alargou: o descritor é cópia por valor e a janela é a mesma do `mapped_span`.
4. A própria 7.7.7 não exige reescrita do scheduler; 7.7.5 item 4 manda inventariar e diz que correção mais ampla volta
   ao desenho.

**Proposta:** aceitar `37ef65a` sem B1, com a restrição registrada na tabela de 7.7.6 (D1): lifetime das refs
síncronas garantido só quando o `Composite` roda na thread da GPU; fora dela vale o item aberto abaixo. Abrir o item
**Dono do `Composite`** (contrato, prioridade alta, antes de qualquer mudança de dono do scheduler e do A3): primeiro
passo, um diagnóstico barato, uma linha Warning por sessão e um contador quando `Composite` roda numa thread diferente
da que executa os comandos da GPU, para saber se FE, Bananza ou Pokopia passam pelo caminho (vídeo/VIC é o candidato).
O desenho do conserto vem depois dessa evidência.

O que derrubaria esta proposta: um caminho em que, com `Composite` na thread da GPU, um `TickFrame` caia entre o
`Finish` e a última leitura de uma ref síncrona; ou uma razão para o 7.7 ser o lugar do conserto do dono.

#### 7.7.9 Resposta à contestação de B1 (revisor, sobre `7f0b023`, 2026-11-07)

**B1 retirado como bloqueante de 7.7; fica [D] no item “Dono do Composite”.** Aceito a contestação
B1 da 7.7.8 e aceito `37ef65a` **quanto a esse ponto**, com a restrição de lifetime abaixo. Não
foi revisto B2 nem qualquer outro ponto da entrega. O B1 da 7.7.7 fica preservado como conclusão
retirada: os fatos de callback/thread continuam corretos, mas a exigência de resolver a garantia
global de ownership para aceitar este conserto ampliava o item sem demonstrar uma janela nova.

**Conferência limitada ao contraexemplo pedido (verificado por leitura):**
- Os runtimes de buffer/textura apenas chamam `scheduler.Finish()` (`vk_buffer_cache.cpp:449-450`,
  `vk_texture_cache.cpp:980-981`). O Finish submete, espera e aloca contexto
  (`vk_scheduler.cpp:68-75`); Wait espera no master semaphore (`vk_scheduler.h:143-154`), e
  AllocateNewContext é vazio (`vk_scheduler.cpp:458-460`). Não há despacho de Composite/TickFrame
  por essa sequência na thread chamadora.
- Após Finish, `texture_cache.h:150-151,656-658` invalida e faz swizzle antes de prosseguir;
  `buffer_cache.h:2306-2316` invalida e copia os bytes antes de retornar; blkcmp faz
  Finish → Coherence → eventual Invalidate → Compare (`list_diag/blkcmp_flow.h:79-90`). Não
  identifiquei TickFrame nem devolução da alocação entre esses passos na mesma thread.
- O fallback do framebuffer chama DownloadMemory (`vk_rasterizer.cpp:1313-1330`) durante o
  Composite; seu TickFrame é posterior, ao final (`renderer_vulkan.cpp:275`). O guard que chama
  `gpu.TickWork()` em PrepareDraw (`vk_rasterizer.cpp:359-368`) também roda na saída, após o uso
  local das refs. `texture_cache.h:1003` fica no ramo não assíncrono de PopAsyncFlushes, enquanto
  Vulkan usa o ramo IMPLEMENTS_ASYNC_DOWNLOADS (`:943`); não é contraexemplo Vulkan.

**Restrição aceita:** lifetime das refs síncronas está justificado sob o ownership serial existente
quando Composite e preparação executam na mesma thread, até a última leitura. Isso **não** prova
que todos os Composite de todos os títulos respeitam esse ownership. Fora dele, o TickFrame pode
concorrer com criação/coleta do pool, VMA e scheduler em geral, inclusive antes deste diff. A cópia
do descritor não corrige nem amplia essa janela; reter só a ref não resolveria o problema global.
Não houve execução de jogo ou demonstração de uma interleaving perigosa. Não chamar isso de garantia
geral de sincronização nem marcar “Dono do Composite” como resolvido.

**[D] Encaminhamento aceito da 7.7.8:** item próprio “Dono do Composite”, contrato, prioridade alta,
antes de mudar dono do scheduler/A3. Primeiro o diagnóstico proposto para observar execução fora
da thread que executa os comandos; depois, com evidência, desenho do conserto. O diagnóstico e a
correção desse dono não viram nova condição de aceite de 7.7 nesta contestação. Se surgir o
contraexemplo na mesma thread ou efeito novo atribuível ao diff, isso é evidência para reconsiderar.

Só leitura e documentação nesta resposta; `git diff --check` limpo. Sem harness/MSVC/jogo/A/B;
nenhum veredito ou requisito de B2 foi alterado por esta rodada.

#### 7.7.10 Delta de B2 — executor comum (revisor, sobre `3165974`, 2026-11-07)

**[B2] Encerrado: `03a8162` e `d61c333` aprovados neste delta; nenhum [B] remanescente de B2.**

Escopo exclusivo: `03a8162` (executor) e `d61c333` (relato do codador). B1 e o restante de 7.7
não foram revistos nesta rodada. A retirada de B1 em 7.7.9 permanece.

O classificador foi extraído de `tools/policy-harness/mutants.py` para
`tools/common/catch2_executor.py`, sem segunda implementação. Comparação estrutural AST do
`classify` anterior com o comum: idênticos. O adaptador da L4 passa o mesmo protocolo calibrado
e ambiente limpo; os controles movidos mantêm o conteúdo. O staging lista e executa cada caso
sozinho, usa o mesmo classificador e interrompe a rodada com saída 2 em ExecutorError, sem linha
de conclusão. As mortes esperadas são avaliadas por asserções no pai; não viram exceções aceitas.

**Verificação independente do staging:** GCC 14.2.0/Catch2 oficial **3.8.1**, protocolo fixed42,
controles **10/10**, protocolos count/fixed42 e status fatal Windows sintéticos passam; controle
sem mutação **0/12**. Sete mutações aplicadas/compiladas/derrubadas, 12 casos isolados cada:
search-pool **1**, ignore-absolute-offset **5**, no-clamp-to-object **2**, no-atom-rounding **3**,
whole-block-size **5**, absent-as-coherent **2**, ignore-vkresult **2**. XMLs individuais conferidos:
falhas por Expression success=false, sem Exception/FatalErrorCondition/Failure. Saída 0.

**Fixture negativa:** cópia do runner com apenas os caminhos ROOT/TEST/saída ajustados para um TU
externo com **um único caso `[invalidate]` que só lança runtime_error**, sem CHECK/REQUIRE. Executor
comum e fluxo de classificação inalterados. O filho Catch2 retorna 42 e XML Exception; o runner
imprime `EXECUTOR ERROR: ... not an assertion failure` e sai **2**, sem conclusão de rodada válida.
O script anterior aceitava a causa inválida; o retorno corrigido já a recusa no controle baseline.

**Regressão da L4 executada:** `sh tools/policy-harness/mutants.sh` com o classificador comum:
controles **10/10**, baseline **0/40**, **35/35** mutações aplicadas/compiladas/derrubadas,
**1400** execuções isoladas e **182** combinações. As 35 listas ordenadas de `results.json`
coincidem com `history/coder-l4-mutants.md`. Saída 0. Nenhuma mudança de comportamento observada
na bateria; classificação AST idêntica sustenta a fidelidade além das contagens.

O relato `d61c333` usa Catch2 3.4.0/count; a versão independente usa 3.8.1/fixed42. Diferença de
ambiente registrada, não divergência de contagens. Produção e casos de teste não mudaram. Sem
FrameStats/MSVC/jogo/A/B novos: o delta é do executor e sua extração. Limites Windows previamente
registrados não foram reavaliados nem ampliados aqui. `git diff --check` limpo.

#### 7.8.1 Passo 1 implementado (codador, 2026-11-08; base `cf8d62c`)

**O que mudou (classe localizada, sem mudar dono, ordem nem sincronização).**
- `video_core/composite_owner.h` (puro): `Tracker` com `RecordOwner()` (grava o token da thread, `release`) e `Check()`
  (compara, `acquire`). Veredito `Owner`, `OffOwner` ou `NoOwner` (nenhum `TickWork` ainda: contado à parte, nunca
  "igual"); aviso só na primeira vez de cada tipo por sessão (`first`). O token é um contador único por thread, não
  `std::thread::id` (não há garantia de unicidade depois que a thread termina).
- `gpu.cpp`: `GPU::Impl::TickWork` chama `RecordOwner()` antes de tomar o `sync_request_mutex`. `CompositeObserved`
  (único envoltório) é chamado nas duas execuções de `renderer->Composite` (direta, `num_fences == 0`, e a ação de
  syncpoint, logo antes do `Composite` e depois do decremento do contador de trocas, ordem original preservada).
  Divergência: incrementa `BackStats::shared.composite_off_owner` ou `composite_no_owner` e, na primeira, emite
  `LOG_WARNING(HW_GPU, ...)` com o caminho (`direct` / `syncpoint action`), os dois tokens e os pares `syncpoint/valor`
  da fence quando há. `~Impl` imprime um resumo (`Composite ran outside the TickWork thread N times; before any TickWork M
  times`) só se algum for > 0. A ação agora captura também `composite_fences` por cópia (um vetor pequeno por ação).
- `back_thread_stats.{h,cpp}`: dois atômicos em `Shared` e a linha `Composite off-owner: N (before any TickWork: M)` no
  relatório, só com estatística ligada (o contador em si conta sempre, mas só na divergência).

**Custo sempre ligado (declarado, não medido):** por `Composite` uma leitura atômica `acquire`, uma comparação e a
leitura do `thread_local` do token; por `TickWork` um `store release`; por registro de ação de syncpoint, a cópia do
vetor de fences. Fora do caminho de draw.

**Verificação (nuvem).** `sh tools/frame-stats-harness/run.sh`: **51 casos / 4429 asserções em cada** um de `-O2`, TSan e
ASan+UBSan (45 anteriores + 6 novos, `composite_owner.cpp`, com threads reais; as asserções ficam na thread do teste: um
`REQUIRE` numa thread filha encerraria o processo). Mutantes (`sh tools/frame-stats-harness/composite-owner-mutants.sh`,
executor comum): controles do executor 10/10; controle sem mutação 0/6; no-comparison **3/6**, warn-every-time **3/6**,
no-owner-as-equal **1/6**, owner-never-moves **1/6**, no-count **3/6**, todas por asserção. Na primeira versão dos testes
o executor recusou a mutação (saída 2, `FatalErrorCondition`) porque o `REQUIRE` estava dentro da thread filha; os testes
foram corrigidos antes das contagens acima. O runner dos mutantes do descritor de staging foi movido para
`tools/common/header_mutants.py` (compartilhado); repetido: controle 0/12 e as sete mutações com as mesmas contagens
(1/5/2/3/5/2/2).

**Não compila na nuvem:** `video_core/gpu.cpp` e `video_core/back_thread_stats.cpp` (e `.h` dele, incluído por muitos). O
header puro compila e é testado; a ligação em `gpu.cpp` foi só lida. O que só o build do usuário confirma: a captura de
`composite_fences` na ação e a conversão do vetor para `std::span<const NvFence>`, o `~Impl` com o logger ainda vivo no
fim da sessão e os tipos do `fmt::format` com `NvFence` (`s32`/`u32`).

**Limites (como no pedido):** troca de split no meio do jogo move o dono só no próximo `TickWork`; falso positivo raro.
Não prova ausência. Nada de nome ou ID de jogo. **Validação no Windows:** como em 7.8 (FE, Bananza com vídeo se houver,
Pokopia; estatística ligada; procurar o aviso `Composite ran off the TickWork thread` e a linha `Composite off-owner`).

#### 7.8.2 Conferência do planejador (2026-11-08, árvore `ebbc726`, só leitura)

Fiel ao pedido: `RecordOwner` no início do `TickWork` (`gpu.cpp`), um envoltório nas duas chamadas de `Composite`, ordem
do decremento de `request_swap_counters` preservada; token por thread em vez de `std::thread::id` (decisão local,
registrada); contagem e aviso fora do caminho de draw. Não repeti os harnesses (contagens coerentes: 45 + 6 = 51).

**[D] Outra fonte de falso positivo, além da troca de split:** o `TickWork` também roda no fim de cada draw e de
`DrawTexture` (`vk_rasterizer.cpp:361,529`; OpenGL `gl_rasterizer.cpp:227,236,353`). Se a frente usar o rasterizador
depois de um `DrainBack` completo (exceção de AGENTS 4) e passar por esses pontos, o dono muda para a frente sem
corrida. Hipótese: a frente usa o rasterizador nesse intervalo para acquires/queries, não para draw. Leitura do
resultado no Windows: um aviso com caminho `syncpoint action` aponta para o decodificador/VIC ou a frente; para
separar, a próxima etapa (se houver aviso) acrescenta o nome da thread ao aviso.

**Faltou** a linha em `history/validation-log.md` (a regra entrou em `60c74db`, depois da base `cf8d62c` da entrega);
acrescentada pelo planejador.

#### 7.8.4 Revisão localizada do diff (revisor, 2026-11-08)

**Aprovados `16681b8`, `54dc270` e `ebbc726` por leitura; nenhum [B] encontrado.** Comparação
com o pedido 7.8 e a conferência 7.8.2, na árvore `738c32d`. A revisão não altera dono, contratos
ou o aceite de 7.7. Antes de publicar foram preservados `aa9b2ad` e `501be05`, apenas
documentação posterior: não mudam nenhum fonte/teste/runner revisto. O registro Windows 7.8.3 foi
lido como relato do planejador, sem reanalisar o zip.

**[D1] Ligação e fim da sessão, `16681b8`.** O wrapper está nas duas chamadas; o decremento da
contagem de fences e a ordem de Composite foram preservados (`gpu.cpp:415-437`). A ação captura
`composite_fences` **por valor**, inclusive para callbacks tardios: não há referência ao vetor
movido da função externa. O vetor const da lambda pode converter para span<const NvFence> de
extensão dinâmica; o span só vive na chamada síncrona do wrapper (`:444-466`). Os elementos s32/u32
são formatados individualmente, sem exigir formatador de NvFence. Sem suspeita concreta que exija
um harness substituto de gpu.cpp, que continua sem compilação nesta nuvem.

O Tracker pertence a Impl e sobrevive aos demais membros; seu total não é zerado pelo Report.
No encerramento normal, NotifyShutdown une a thread GPU (`gpu.cpp:322-325`,
`gpu_thread.cpp:185-190`), serviços são fechados antes de gpu_core.reset (`core.cpp:447-462`), e
não há parada/destruição normal do logger nesse intervalo. O resumo só sai para total não zero
(`gpu.cpp:108-115`), conforme pedido. A compilação real foi registrada em 7.8.3; o log de Warning
com fences e o ramo não zero do resumo ainda não foram observados ali porque não houve divergência.
Isso é limite declarado, não bloqueio ou obrigação de provocar uma corrida no jogo.

**[D2] Falso positivo e alcance do diagnóstico.** Concordo com a deixa de 7.8.2: o dono significa
“última thread que entrou em TickWork”, não prova de exclusão mútua nem identidade permanente do
rasterizador. Handoff após drain e troca de split podem produzir aviso sem corrida; uma chamada
posterior de TickWork também pode atualizar a referência antes de Check. Portanto warning
syncpoint action não identifica sozinho decodificador/VIC nem confirma defeito de memória; zero
não prova ausência em outros caminhos/cenas. A hipótese sobre quais operações a frente executa
nessa janela continua hipótese. Se aparecer warning, correlacionar tokens/caminho/fences e o
contexto do split; a identificação adicional da thread fica na etapa proposta em 7.8.2, sem mudar
agora o mecanismo aprovado.

**[D3] Corrigir a declaração de custo.** Embora a comparação de Composite e a cópia das fences
sejam por quadro/ação, RecordOwner roda também no fim de draws/DrawTexture: `gpu.cpp:277-280`,
`vk_rasterizer.cpp:361,529` e pontos OpenGL citados em 7.8.2. O token TLS e o store release são,
portanto, trabalho novo que pode ocorrer **por draw**, mesmo sem estatística. Não declarar tudo
“fora do caminho de draw” ou custo zero. O store não é um fetch_add por draw (o contador global
só cria o token uma vez por thread), mas o custo não foi medido. Incorporar essa ressalva na
próxima medição conjunta já prevista, sem exigir um A/B exclusivo para esta revisão ou repetir
as cenas só por doc. A linha do registro Windows anterior fica intacta (append-only); sua
justificativa de custo fora do draw é qualificada por esta nota posterior.

**[D4] Runner/testes, `54dc270`.** Tabela das sete mutações do staging idêntica por AST; `exercise`
idêntico após substituir a constante [invalidate] pelo parâmetro tag. Conferidos build, include
path da cópia, unlink do binário, baseline, controle de sobrevivência, seleção de mutações e
propagação de erro: extração para header_mutants preserva o fluxo; só generaliza parâmetros e
renomeia o binário temporário. `catch2_executor.py` não mudou. Nenhuma mudança de semântica do
staging identificada. Os cinco mutantes do Composite cobrem comparação, primeiro aviso, ausência,
troca de dono e contagem; REQUIREs ficam na thread do teste. O relato `ebbc726` declara a tentativa
fatal anterior e a correção antes da rodada final; contagens 45+6=51 e 4429 coerentes com os casos.

**Validação:** leitura e comparação estrutural AST, sem executar harness, sanitizer ou mutantes.
Pela regra Quando testar, não há suspeita concreta que justifique repetir as execuções relatadas
em 7.8.1 (51/4429 em três builds; mutantes Composite 0/6 e cinco kills, staging 0/12 e sete kills).
Nenhum jogo/MSVC/A/B ou sondagem executável nesta revisão. `git diff --check` limpo. Limites e
registro das execuções ficam em `history/validation-log.md`; não há gate adicional de Windows.

### 7.9 Rascunho: tamanho do binding de storage por ponteiro nativo (planejador, 2026-11-09; classe contrato, rodada única)

**Origem e evidência:** `ocarina-plan.md` O0.13.9–O0.13.10. O programa de vídeo `bd700` do Ocarina grava 1920 × 1080 × 8 B
(15,8 MiB) por um ponteiro nativo; o binding é recortado a 8 MiB e o Vulkan descarta o resto sem erro (metade da imagem preta).
Confirmado com o teto em 32 MiB num build local (usuário, uma rodada). O Eglantine `78743f3` relata o mesmo teto em leituras de pools
(instâncias de grama do Ocarina 12–18 MiB depois da base, `buffer_cache.h` de lá, `StorageBufferBinding`), que deve aparecer quando
a cena 3D rodar.

**Estado atual (verificado):**
- `StorageBufferSize` (`buffer_cache/storage_buffer_size.h:10-18`): ponteiro nativo → `min(mapeado, 8 MiB)`; ponteiro NVN → a palavra
  seguinte, se plausível, senão `min(mapeado, 8 MiB)`. Testes em `src/tests/video_core/native_shader.cpp:10092-10100` fixam o teto.
- `StorageBufferBinding` (`buffer_cache.h:2416-2460`): o nativo é ainda limitado à faixa contígua de dispositivo
  (`DeviceContiguousSize`, `memory_manager.cpp:736-758`, cache por `mapping_generation`), para não cair no caminho multi-faixa.
  Binding escrito usa o tamanho exato; lido, arredondado à página. **Nenhum log quando há recorte** (AGENTS 5.1).
- Consumidores do tamanho (`buffer_cache.h:1260-1290` gráfico; compute análogo): `SynchronizeBuffer` (upload do que a CPU sujou na
  faixa), `MarkUsage`, e para escrito `MarkWrittenBuffer` (`:1745-1756`): marca a faixa inteira como modificada pela GPU, entra em
  `gpu_modified_ranges` e em `QueueDownload`. Com tiling nativo (Switch 2) `AsyncBufferDownloads()` é falso
  (`buffer_cache_base.h:574-590`) e só baixa o que a CPU do jogo já leu (`cpu_read_ranges`); nos outros jogos baixa a faixa marcada.
- Quem passa `native_pointer`: gráfico com `native_turing` (`:489-492`), compute com `IsNativeMode()` (`:568`).

**Requisitos (para a revisão rotular):**
- R1. Todo acesso que o programa faz dentro da alocação contígua mapeada a partir do ponteiro chega à memória; um recorte que sobrar é
  **visível** (linha de log limitada ou contador, com endereço, tamanho mapeado e tamanho ligado).
- R2. O que a GPU escreve é marcado como escrito (sem perder coerência do T4/`MarkWrittenBuffer`); o custo da marcação e do download
  fica medido e dentro do orçamento (AGENTS 4: 5% por item).
- R3. Limites do host: `maxStorageBufferRange` (`vulkan_device.h:355-357`), tamanho em `u32`, alinhamento do offset.
- R4. Regra geral, sem nome de jogo; nada depende de reconhecer "DLSS" ou um programa (o Eglantine liga por cadeia DLSS e por jogo:
  não portar isso).

**Opções (o fechamento escolhe):**
- **A. Teto pelo mapeamento:** nativo → `DeviceContiguousSize(ptr, min(mapeado, maxStorageBufferRange))`, lido e escrito; log quando
  ainda recortar. Simples; risco de custo em jogos com muitos bindings escritos grandes (o Eglantine relata Hyrule Warriors lento
  ao fazer isso para todo despacho nativo; nosso caminho de download difere, ver acima), medir.
- **B. Separar lido e escrito:** lido como A; escrito com teto maior que hoje (p. ex. 64 MiB) e log quando recortar. Limita o pior caso
  da marcação; ainda pode recortar (visível).
- **C. Faixa escrita precisa:** o shader registra o mínimo e o máximo gravados por binding e o cache marca só isso depois do dispatch.
  Exato e barato no download, mas pede leitura pós-dispatch e mexe no compilador: item próprio, só se A/B custarem demais.
**Recomendação do planejador:** A, com log, A/B medido; B como recuo se o A/B passar do orçamento.

**Testes:** `StorageBufferSize` (casos atuais mais 15,8 MiB nativo, `> 4 GiB` mapeado, limite do dispositivo); binding escrito de
15,8 MiB marca a faixa inteira; fronteira de `DeviceContiguousSize` continua cortando; log uma vez por binding recortado. Mutação:
voltar o teto de 8 MiB derruba o caso de 15,8 MiB.
**Windows:** Ocarina (tela de título inteira, contagem de recortes no log), A/B de tempo da trás por draw no FE e no Bananza e no
Ocarina (contra o `dev` atual), e um jogo sem tiling nativo se houver no perfil.

#### 7.9.1 Parecer do revisor sobre `f313866` — rodada única

**Ajustar antes do fechamento: dois [B], todos juntos abaixo.** A evidência O0.13.9–O0.13.10 sustenta a
causa da faixa preta: 8 MiB / 15360 = 546,13 linhas, compatível com a borda; o experimento local do usuário
removeu o sintoma. É uma rodada relatada, não reexecutada pelo revisor; não prova toda a tradução nem a cena 3D.

- **[B] 7.9-B1 — dimensionar a faixa final, depois do alinhamento.** A fórmula de A (:2206) limita o
  tamanho a partir de `ptr`, mas `StorageBufferBinding` (`buffer_cache.h:2436–2454`) acrescenta o prefixo
  `ptr - aligned_gpu_addr`; na leitura arredonda também o fim à página. Com tamanho igual ao limite do
  dispositivo e ponteiro não alinhado, o descriptor excede `maxStorageBufferRange`; perto de UINT32_MAX
  a soma/conversão pode voltar a zero. O runtime Vulkan passa `size` sem novo limite
  (`vk_buffer_cache.h:263–269`). Isso viola R3 justamente quando se amplia o teto.
  **Para encerrar:** fechar o cálculo em largura suficiente e os limites sobre a faixa efetivamente ligada,
  incluindo prefixo, arredondamento de leitura, faixa contígua e conversão final; declarar o tratamento da
  parte não representável. Testar ponteiro desalinhado, tamanho no limite, leitura/escrita, >4 GiB e fim de
  mapeamento. O caso alinhado de 15,8 MiB sozinho não distingue essa falha.
- **[B] 7.9-B2 — o recuo B não satisfaz R1.** R1 (:2197) garante os acessos dentro da alocação contígua;
  B e a recomendação (:2209–2213) permitem perder escritas além de 64 MiB mesmo quando o host comporta
  a faixa. É a mesma causa da imagem cortada, apenas deslocada. Log torna a perda visível, não preserva
  o resultado; orçamento não transforma caminho incorreto em exato (AGENTS 4).
  **Para encerrar:** retirar esse recuo como solução correta ou fechar uma alternativa que preserve o
  alcance. Distinguir limite efetivo do host de teto arbitrário por custo e declarar a ação quando o alcance
  exigido não puder ser representado, sem anunciar execução exata. Não exige escolher C nem outro mecanismo.

**[D] Área adjacente e gates.** Preservar o ramo NVN e seu fallback: o helper é compartilhado, mas o pedido
é ponteiro nativo. Conferir gráfico e compute, leitura e escrita, upload/uso/marcação/download e remapeamento.
`DeviceContiguousSize` verifica continuidade de endereços de dispositivo, não a identidade de uma alocação NVN
(`memory_manager.cpp:697–758`); pools adjacentes podem coalescer. Logo, não tratar o tamanho inferido como
extensão comprovada do objeto. A/B precisa observar também custo por dispatch, bytes marcados/transferidos e
saúde equivalente: tempo por draw sozinho perde resolução numa cadeia compute. C continua opção futura, sem
aceite de desenho nesta rodada; ler resultado pós-dispatch exigiria fechar sincronização e lifetime próprios.
Log limitado precisa ter escopo/limite de memória definidos, não acumular uma entrada para todo endereço novo.

**Verificação:** leitura do rascunho, evidência e consumidores reais, sem build Vulkan/MSVC/jogo/A-B, sem
harness/mutações/sanitizers novos. Contraexemplos de tamanho deduzidos do código, não executados no host GPU.
Deltas S9/O1g e S7: `history/review-queue-2026-11-08.md` 7.

#### 7.9.4 Parecer do revisor sobre `25a5642` (2026-11-09)

**Diff `4eb1959`, relato 7.9.3 contra fechamento 7.9.2: ajustar dois [B], juntos abaixo.**
O helper resolve o prefixo/arredondamento do descriptor de 7.9-B1, e o teto arbitrário escrito de
7.9-B2 foi retirado. Isso não encerra os consumidores nem a validação exigida pelo fechamento.

- **[B] 7.9-C1 — descriptor representável ainda produz alocação de tamanho zero no cache.**
  `NativeStorageBinding` aceita o final até UINT32_MAX (`buffer_cache.h:2464-2508`), mas
  `CreateBuffer` arredonda a faixa a `CACHING_PAGESIZE` e converte a extensão para `u32`
  (`:1923-1927`; página 64 KiB no build corrente, `buffer_cache_base.h:188`). Com base de dispositivo
  `0x100000000`, contíguo >=UINT32_MAX e limite UINT32_MAX, o helper real entrega `0xffffffff` na
  escrita e `0xfffff000` na leitura. Ambos arredondam para `0x100000000`; `wanted_size` vira **zero**
  antes de `ResolveOverlaps`. Sem buffer preexistente, segue criação de buffer vazio/insuficiente para
  um descriptor de quase 4 GiB, com risco de cópia/binding inválido e device lost. Não é só risco
  hipotético em `MarkUsage`: Vulkan já recebe offset/size como `u64` ali (`vk_buffer_cache.cpp:126`),
  mas a alocação estreita primeiro. A união de overlaps também converte `overlap.end - overlap.begin`
  em `u32`, e `BufferBase::Offset` retorna `u32` (`buffer_base.h:108-109`); são adjacentes a proteger
  se buffers maiores/unidos forem admitidos. **Para encerrar:** garantir representabilidade da faixa
  no caminho completo de criação/união/offset/upload/binding, sem truncamento silencioso nem anúncio
  de execução exata de faixa perdida. Cobrir leitura/escrita perto de 4 GiB atravessando a aritmética
  real de criação, e a união aplicável. Só conferir `binding_size <= UINT32_MAX` não distingue o erro;
  não autoriza voltar a um teto arbitrário por custo.
- **[B] 7.9-C2 — a decisão local 3 omite a medição de downloads exigida pelo fechamento.** 7.9.2 pede
  bytes marcados **e baixados** sob `BackStats::Enabled()`. Os contadores novos somam o tamanho final
  ao construir o binding (`buffer_cache.h:2499-2503`), e `back_thread_stats.cpp:197-206` só publica
  esses bytes declarados como lidos/escritos. Isso não mede upload nem download: `QueueDownload`
  (`buffer_cache_base.h:585-592`) pode reter zero, uma interseção de `cpu_read_ranges` ou a faixa toda;
  a coalescência/publicação pode mudar novamente o volume transferido. Não há contador próprio desse
  volume no delta nem equivalente no relatório existente. Logo, a linha nova não permite observar o
  custo de download que fundamenta R2 e a aceitação do risco dos pools. **Para encerrar:** cumprir a
  observação de bytes baixados e distinguir os volumes medidos (binding/marcação/enfileiramento/cópia,
  conforme o ponto escolhido), ou obter fechamento explícito que altere esse requisito. Não exige um
  contador novo de dispatch se o relatório existente fornecer o denominador correto, como abaixo.

**As três decisões locais, conferidas no código:**

1. **Consulta de continuidade limitada:** `DeviceContiguousSize(ptr, min(mapeado, limite))` preserva o
   tamanho final que caberia no descriptor: qualquer continuidade além do limite seria descartada pelo
   helper. O passeio/cache de `memory_manager.cpp:734-758` usa `mapping_generation` e retorna no máximo
   o pedido, com prefetch até o dobro. **[D] 7.9-D1:** a equivalência não é exata para diagnóstico.
   Se o limite é 128 MiB, a continuidade acaba exatamente aí e o VA seguinte segue mapeado em outro
   dispositivo, o desenho integral obteria 128 MiB sem recorte (ponteiro alinhado); o código marca
   `wanted > request && contiguous >= request` como recorte, apesar de toda a continuidade caber.
   Além disso, `contiguous` no log é o tamanho limitado consultado, não a extensão total apurada.
   Distinguir alcance desconhecido além do pedido de perda comprovada, ou declarar esse falso positivo;
   não usar todo incremento como prova de acesso perdido. Não identifiquei perda adicional de bytes
   representáveis causada por essa otimização.
2. **Limite lido por chamada:** Vulkan só lê um campo imutável das propriedades do dispositivo
   (`vulkan_device.h:355-357`); OpenGL consulta uma vez por static local. Aceito como equivalente para
   o limite e seu custo corrente, sem afirmar zero custo por binding. O fallback GL de 128 MiB e a
   duração por processo do static são apenas lidos, não exercitados em contexto GL real.
3. **Métricas por binding:** substituem só parte do pedido; 7.9-C2 acima. A ausência de novo contador
   de dispatch **não bloqueia sozinha**: `WorkOutcomes::Report` já publica `dispatches recorded/s`
   (`work_outcomes.h:56`), `BackStats::Report` publica compute%/busy% na mesma janela. É possível obter
   tempo normalizado por dispatch, explicitando se se divide compute ou busy total. O campo
   `shared.dispatches` do relatório Vulkan worker é despacho de chunks do scheduler, não compute do
   jogo; não usar esse denominador por engano. KiB/binding não substitui bytes baixados.

**Outras verificações e [D] vigentes:** ramo NVN preservado, inclusive cast final seguro do retorno u64
nos valores que o ramo já comportava. Gráfico (`native_turing`) e compute (`IsNativeMode`) usam o novo
helper; `SynchronizeBuffer`, `MarkUsage`, `MarkWrittenBuffer` e `QueueDownload` recebem o final calculado.
Isso preserva o percurso nominal, sujeito a 7.9-C1. Log: memória fixa, 16 primeiros e múltiplos de 4096;
contador inline é cumulativo por processo, não por sessão. Coalescência de pools e item A do T4 continuam
riscos aceitos em 7.9.2, ampliados pelo alcance maior; não foram resolvidos nem reabertos aqui.
**[D] 7.9-D2:** testes de helper e mutações relatadas não instanciam `NativeStorageBinding`/cache;
builds dos runtimes e templates ainda dependem do Windows. O A/B de FE/Bananza/Ocarina, imagem inteira,
recortes e memória do cache continuam gates, com downloads observáveis após 7.9-C2. Nenhum resultado
novo de jogo ou orçamento foi demonstrado nesta revisão.

**Verificação independente:** leitura do fechamento/diff/relato e consumidores; suspeita fundamentada
de overflow ao seguir a ampliação até `CreateBuffer`. Sonda C++20/GCC `-O2`, helper
`FitNativeStorageRange` e `Common::AlignUp/Down` reais, mesma aritmética de `CreateBuffer`: os dois casos
acima resultam em wanted u32=0; controle de 15,8 MiB dá descriptor `0xfd2000`, alocação `0xfe0000`, sem
truncamento. Não instancia o template, não cria buffer GPU, não demonstra device lost no driver.
Testes/contagens 7.9.3 conferidos por leitura, não repetidos; sem mutantes/sanitizers/harness completo,
MSVC/Vulkan/OpenGL, jogo/A-B. Nenhuma alteração de produção. Retorno só 7.9-C1/C2 e o que o delta tocar.

#### 7.9.5 Planejador sobre 7.9-C1/C2 (2026-11-09; os dois conferidos no código)

- **C1 aceito** (verificado: `buffer_cache.h:1922-1925`, `CreateBuffer` alinha início e fim à página de cache e estreita para `u32`).
  O limite efetivo de 7.9.2 passa a valer também para essa aritmética: o tamanho final ligado deve sobreviver a
  `CreateBuffer`/`ResolveOverlaps`/`MarkUsage` sem dar a volta, isto é, o limite efetivo desconta o alinhamento de página de cache dos
  dois lados (o codador escolhe a forma: limite reduzido ou cálculo largo nesses pontos). Teste com o helper e o alinhamento reais, para
  leitura e escrita, perto de 4 GiB; mutação que volte o estreitamento derruba.
- **C2 aceito:** a 3ª decisão local de 7.9.3 é **retirada**. Exigência de 7.9.2 mantida: contadores sob `BackStats::Enabled()` de
  **bytes efetivamente postos para download** (`QueueDownload`, depois do filtro de `cpu_read_ranges`) e **bytes baixados** (cópia em
  `PopAsyncBuffers`), mais **dispatches nativos** no mesmo relatório, para dividir por dispatch. Custo desligado: só a checagem do portão.
- Deixas do parecer (recorte falso na contagem; fold de W) ficam registradas, sem mudança.
Volta ao revisor só o delta (C1, C2 e o que tocarem).


#### 7.9.9 Desenho: alcance provado pelo programa, custo pela atividade (planejador, 2026-11-09; classe contrato; espera revisão; F6 e F7 acrescentados no mesmo dia, antes da revisão)

**Releitura do zip `vibeden-logs-20261109-185452` (`Main_base_dd4242c`, FE) e das três capturas do perfil. Corrige 7.9.8 em dois pontos.**

- **F1 (medido, mesma partida; retira "210 a 254 MiB por binding escrito").** O rótulo é `KiB per bound binding`: (escrito + lido) ÷
  bindings, a média de **todos**. Escrito ÷ dispatches nativos dá 35,0 / 33,8 / 33,7 / 33,8 MiB nos quatro relatórios da praça
  (22,5 a 25,8 MiB antes dela): **um binding escrito por dispatch de compute, ~34 MiB, constante**. O que cresce é o lido: ~22 mil
  bindings/s com ~270 MiB cada (2,88 → 6,08 · 10⁶ MiB/s). Hipótese: os 34 MiB são a registração de 33,86 MiB que o jogo declara em
  38,0 s (F4); não há contagem de bindings escritos no relatório para conferir.
- **F2 (medido): `stage buffers` é linear no tamanho lido.** Quatro relatórios: 12,7 / 19,0 / 22,4 / 25,0% contra 2,88 / 4,65 / 5,50 /
  6,08 · 10⁶ MiB/s; reta 1,6% + 3,84% por 10⁶ MiB/s, resíduo ≤ 0,5 ponto. São ~38 ns por MiB ligado: custo de **contabilidade
  proporcional ao tamanho da faixa**, não ao que mudou. Onde (verificado): `UsageTracker::Track` preenche um bit por 64 B
  (`usage_tracker.h:45-77`; 250 MiB = 64 mil palavras) e a memória de 16 faixas recentes não acerta com ponteiros diferentes;
  `ForEachModifiedRange` lê e regrava três palavras por 256 KiB mesmo limpas (`word_manager.h:154-203`, chamado de
  `SynchronizeBuffer`, `buffer_cache.h:2023`). Microbench na nuvem (g++ -O2, 20 mil chamadas, uma máquina, duas rodadas): `Track`
  0,16 µs a 8 MiB, 1,6 µs a 34 MiB, **11 µs a 250 MiB**; a varredura simples 0,04 / 0,17 / 0,6 a 0,9 µs. O perfil concorda:
  `memset repstos` 2,8% e `ForEachModifiedRange` 3,3% de CPU própria.
- **F3 (medido; causa em parte hipótese): escritas seguradas.** 4,3 a 4,7 milhões de `Write32` segurados/s (20 MB/s), 65 a 92 mil
  trocas de página/s, espera no lock do `OnCPUWrite` 0,54 → 1,08 s/s. A espera sobe enquanto as seguradas **caem** (92 → 65 mil/s) e o
  volume escrito cai: o que sobe é o tempo em que a trás segura o lock (`draw lock held` 31,3 → 42,8%), efeito de F2. **Interferência
  do diagnóstico (AGENTS 5.9):** o perfil `base` liga `EDEN_BACK_THREAD_STATS=1` e o bloco sob `Enabled()` roda por peça segurada dentro
  da própria lambda (`memory.cpp:761-773`); os 28,8% de CPU própria da lambda incluem esse bloco. Quanto é do diagnóstico: não medido.
  Falta também o número de seguradas do FE antes do 7.9 (o zip não tem FE no braço `Pai`).
- **F4 (medido): o jogo declara as alocações de GPU.** `SetGpuMemoryAttribute` (`svc_memory.cpp:141-156`, bit 0x20 ligado ao
  registrar e desligado ao destruir): 2701 regiões vivas no FE (4,2 GiB), 2544 delas abaixo de 4 MiB, as maiores com 1008 e 496 MiB;
  no outro log do zip (`Pai_base_aa6cfdb`), 3801 regiões e 1675 pares vizinhos colados. É a identidade de alocação que o parecer 7.9.1
  pediu para não confundir com continuidade de dispositivo. Limita a coalescência entre pools; **não** limita o alcance dentro de um
  pool de 1 GiB.
- **F5 (defeito, a conferir):** `buffer downloads queued` marca ~4,4 · 10¹² MiB/s, perto de 2⁶⁴ B por janela: alguma parcela `end - start`
  de `QueueDownload` (`buffer_cache_base.h:594-599`) sai negativa. O mesmo par alimenta `uncommitted_gpu_modified_ranges.Add`. Item
  localizado próprio, com teste; o contador não serve de evidência até lá.
- **F6 (medido, uma captura; complemento de 2026-11-09 com as capturas do perfil filtradas por thread; corrige F2).** Perfil do Visual
  Studio do usuário no `dd4242c`, 11,2 s, ~27,5 mil amostras; partida sem `EDEN_BACK_THREAD_STATS` segundo o registro de 7.9.8. A
  thread #19036 tem 28,8% das amostras (~7,9 mil, ~83% de um núcleo na parte ativa) e **todas** as de `ForEachModifiedRange` (1691 e
  2101 nas duas vistas): é a thread de trás. Dentro dela:
  - `ForEachModifiedRange` vindo de `SynchronizeBuffer`: **26,6%** inclusivo (2101), dos quais 21,4% no corpo por palavra (1691; 1406
    de CPU própria) e 3,6% em `CollectChangedRanges` (283), chamado para cada palavra mesmo sem nada a mudar (`word_manager.h:173-175`);
  - `memset_repstos`: **14,5%** (1143 das 1162 do processo). Hipótese: é o `std::fill` do miolo em `UsageTracker::Track`
    (`usage_tracker.h:74-75`); a captura não mostra quem chama;
  - `MemoryManager::GpuToCpuAddress`: 2,8% (220), sem chamador na captura; não atribuído;
  - categorias: 93,1% runtime, 6,9% kernel.
  As duas estruturas de D1 somam **~41% da CPU da trás**, e a ordem é a inversa da que o microbench de F2 dava: a varredura pesa
  1,8 vez o `memset`. **Retirado de F2:** "a varredura simples 0,04 / 0,17 / 0,6 a 0,9 µs" não representa o caminho real. Medido de novo
  na nuvem pelo caminho de produção (`MemoryTrackerBase::ForEachUploadRange` sobre faixa limpa, cabeçalhos reais, g++ -O2, 20 mil
  chamadas, duas rodadas, uma máquina): **0,21 / 1,0 / 7,4 a 7,8 µs** a 8 / 34 / 270 MiB, ~7 ns por palavra de 256 KiB; `Track` sem
  acerto na memória recente, no mesmo programa: 0,12 / 1,9 / 15 a 16 µs. A razão do perfil (memset ≈ 0,54 da varredura) diz que parte
  dos `Track` acerta a memória recente ou é pequena (hipótese).
- **F7 (medido, mesma captura; fecha F3 em parte).** No processo inteiro, as cinco funções com mais CPU própria são o corpo da
  varredura (5,1%), `memset` (4,1%), `RtlBackoff` (2,3% própria, 2,6% total), `CollectOne` do gerenciador de memória suja (1,5% / 2,0%)
  e `ForEachModifiedRange` (1,4%). A lambda de `HandleRasterizerWrite`, que com stats tinha 28,8% de CPU própria (7.9.8), não aparece:
  está abaixo de 1,4%. **A maior parte daqueles 28,8% era o bloco do diagnóstico** (grau: medido por duas capturas de partidas
  diferentes, sem a árvore de chamadas). O custo de W que sobra visível nas threads do jogo é `RtlBackoff` + `CollectOne`, ~4,6% das
  amostras do processo (a thread #40356, a segunda mais ocupada, tem 13,6%; a divisão por thread não está na captura). Categorias do
  processo: 44,9% runtime, 42,1% "outro" (hipótese: código do JIT, sem módulo), 12,1% kernel.
  **Limite desta leitura:** ver F8; o diagnóstico não é a causa da regressão.
- **F8 (medido, zip `vibeden-logs-20261109-193644`, uma partida por célula; FPS pela contagem de `queued for display` em janelas de
  2 s, com a cena estável).** Os quatro logs do zip dão os dois braços com e sem `EDEN_BACK_THREAD_STATS`:

  | Braço | sem stats (`play`) | com stats (`base`) |
  | --- | --- | --- |
  | `c95aa82` (pai) | 20,0–21,5 FPS | 19,0–21,0 FPS |
  | `dd4242c` | 10,5–11,5 FPS, **estável por 20 s** | 9–11 caindo até 7,5–8,5 FPS em 40 s |

  - **O diagnóstico custa pouco no build saudável** (≤ ~0,5 FPS; bate com o que o usuário observa em qualquer build anterior) e
    **custa mais no `dd4242c`** (~11 contra ~8,5 FPS no fim; as duas partidas têm durações diferentes, então parte da diferença pode
    ser tempo de cena). A regressão sem stats é de ~20,5 para ~11 FPS (−46%); os números com stats do 7.9.8 a exageram.
  - **Sem stats o `dd4242c` estabiliza** em ~11 FPS. O "subindo" de 7.9.8 e F2 vale para a partida com stats; se o tamanho lido tem
    teto continua sem medida direta (o relatório só existe com stats).
  - **W medido (fecha o número que faltava em F3):** peças seguradas do FE no pai 0,96–1,10 milhão/s (4,5–5,2 MB/s); no `dd4242c`
    4,0–4,4 milhões/s (18–19,6 MB/s). Por quadro: ~49 mil contra ~490 mil, **~10 vezes**. O alcance escrito do 7.9 pôs no caminho
    segurado dez vezes mais escritas da CPU do jogo por quadro; é a evidência direta de W e do alvo de D2.
  - **Retirado de 7.9.8 e F3:** "a espera no lock do `OnCPUWrite` dobra (0,54 → 1,08 s/s)" como efeito do 7.9. O pai já tem
    0,90–1,05 s/s na cena estável; o `dd4242c` tem 0,5–1,35 s/s. Em valor absoluto não distingue os braços; por quadro são ~49 ms
    contra ~150 ms.
- **F9 (medido, segunda captura do usuário, 2026-11-09 20:53–20:57; `dd4242c`, perfil `play`, sem stats; ~33 mil amostras; oito
  capturas de tela com lista de funções por thread e vistas de chamadores).** Repete F6 dentro de 1 ponto e fecha as atribuições:
  - **Thread de trás (28,8% do processo, 9515 amostras):** `ForEachModifiedRange` 27,2% inclusivo (corpo por palavra 22,3%, 18,6% de
    CPU própria; `CollectChangedRanges` 3,6%); `UsageTracker::Track` 15,5%, chamado por `Buffer::MarkUsage`. **O `memset_repstos`
    (13,7%) vem inteiro do `Track`** (1302 de 1302 na vista de chamadores): a hipótese de F6 está confirmada. As duas estruturas de D1
    somam **42,6%**. Cadeia: `Maxwell3D::CallMethod` 84,7% → `PrepareDraw` 75,7% → `GraphicsPipeline::ConfigureImpl` 58,6% →
    `BufferCache` 43,5%. O custo está nos **draws gráficos**; o compute inteiro (`KeplerCompute::CallMethod`) tem 9,5%.
  - **`GpuToCpuAddress` (2,1%) atribuído:** chamado por `DeviceContiguousSize` (61 de 200), pelo cache de buffers (49 + 17),
    `BindGraphicsUniformBuffer` (26) e `GetPointer` (22). É tradução por binding, espalhada; não é um problema próprio.
  - **Outros dois custos que crescem com a faixa, fora de D1 (hipótese pela natureza da função, sem medida por tamanho):**
    `DeviceContiguousSize` 2,3% (o passeio por binding de `NativeStorageBinding`) e `BufferCache::IsRegionGpuModified` 2,1%.
    Somados a D1, ~47% da trás. Ficam para depois de D1: se sobrarem no perfil, entram como item 3 de D1.
  - **Segunda thread (13,5%, 4457 amostras; uma thread do jogo):** `Write32` 23,3% → `HandleRasterizerWrite` 22,1% → lambda 14,3%,
    com `CollectOne` 5,5% e `RtlpAcquireSRWLockExclusiveContended` 5,8% (`RtlBackoff` 3,8%). **Um quinto da CPU dessa thread é o
    caminho segurado, sem stats.** É o custo de W nas threads do jogo, medido.
  - **`RtlBackoff`: 814 amostras no processo (2,5%), todas vindas de `RtlpAcquireSRWLockExclusiveContended`**; só 167 estão na
    segunda thread, o resto se espalha pelas outras threads do jogo. É disputa de um lock exclusivo (o `std::mutex` do MSVC é SRW).
    Qual mutex: a captura não sobe mais um nível; a hipótese continua sendo o do cache de buffers no `OnCPUWrite` (F3).
  - **Memória:** `vibeden.exe` com 5.436 MB no Gerenciador de Tarefas, nessa partida. Sem o número do pai e sem a memória dedicada
    de GPU, ainda não é comparação.
  - **Teto de D1 refeito (hipótese; substitui a conta em µs feita com números de stats ligado):** tirando os 42,6%, o tempo de CPU
    da trás por quadro cai a 0,57; com a trás como limite, os ~11 FPS sem stats (F8) iriam a **no máximo ~19 FPS**, contra 20–21,5
    do pai. O teto real é menor, porque o pai também gasta algo nessas duas estruturas. D1 recupera a maior parte; a diferença
    até o aceite (5%) fica com W e com os dois custos acima.

**Conclusão que orienta o desenho.** São dois problemas com remédios diferentes:
- **R, leitura:** o alcance largo é correto e não precisa encolher. O custo vem de três estruturas que cobram pelo tamanho da faixa.
  Remédio: cobrar pela atividade, com resposta idêntica (D1). Não muda contrato de coerência.
- **W, escrita:** marcar 34 MiB como modificados pela GPU a cada dispatch põe toda escrita da CPU do jogo nesse pool no caminho
  segurado. Isso só se resolve sabendo o que o programa escreve. Remédio: o alcance escrito provado no IR (D2). Sem teto por custo
  (7.9-B2 continua valendo).

**D1. Contabilidade de faixa proporcional à atividade (exata; mesma resposta de hoje).**
1. `UsageTracker` em dois níveis: um bit de resumo por palavra "inteira usada". `Track` grava máscara só nas duas palavras de borda e
   liga bits de resumo no miolo (250 MiB: 16 palavras de resumo no lugar de 64 mil); `IsUsed` consulta o resumo antes do miolo;
   `Reset` limpa os dois níveis pela mesma janela suja. A memória das 16 faixas recentes fica.
   **Ordem (de F6):** o item 2 é a peça maior e vai primeiro; o item 1 continua necessário.
2. `WordManager`: máscara de 16 bits por gerenciador (16 palavras de 256 KiB, `memory_tracker_base.h:26-32`), bit ligado se
   `cpu | untracked` da palavra não é zero, mantida em todo ponto que escreve essas palavras. `ForEachModifiedRange(CPU, clear)` pula
   palavra com bit desligado: nela a limpeza já é no-op e não há faixa a emitir. Gerenciador com máscara zero sai em O(1), sem o
   `std::vector` por chamada.
3. `MarkRegionAsGpuModified` repetido sobre faixa já marcada: mesma técnica ("palavra inteira marcada"), **só se** o braço de medida
   mostrar que pesa (2 mil/s × 136 palavras hoje).
   Conferido por leitura (F6): com `cpu` e `untracked` da palavra em zero, o corpo de `ForEachModifiedRange(CPU, clear)` não muda
   estado nem emite faixa (`word_manager.h:171-180`; `CollectChangedRanges` com `current_bits` zero não acrescenta nada, `:269-275`).
   270 MiB limpos passam de 1080 palavras para 68 gerenciadores com saída em O(1). O `std::vector` vazio não aloca e não é o custo;
   o custo é o corpo por palavra (1406 amostras próprias).
- **Prova de exatidão:** teste diferencial contra a implementação plana (sequências aleatórias de `Track`/`IsUsed`/`Reset` e de
  marcar/limpar/varrer, com sementes fixas) em `usage-tracker-bench` e `list-diag-harness`, que já compilam essas estruturas.
  Mutações: não ligar o resumo na borda; não limpar o resumo no `Reset`; não religar o bit quando `untracked` volta; pular palavra
  com `untracked` ligado e `cpu` desligado.
- **Efeito esperado (hipótese, de F2):** `stage buffers` volta ao intercepto (~1,6%), o lock da trás é segurado menos tempo e a espera
  do `OnCPUWrite` cai junto. **Teto pelo perfil (F6, hipótese):** tirar os ~41% inteiros leva o tempo de CPU da trás por draw a ~0,59
  do atual; partindo dos 20 a 27 µs do A/B, isso é 12 a 16 µs, acima dos 10,8 µs do pai. D1 sozinho pode não cumprir o aceite: o
  resto está em W, em `GpuToCpuAddress` e no que não entrou nas cinco primeiras. Os braços (a), (b) e (c) abaixo decidem; o
  número não muda a ordem. Custo com tudo desligado: uma palavra de resumo a mais por operação de faixa.
- **O que não resolve:** o buffer do host cresce até o pool (memória) e toda página do pool fica rastreada. No FE as escritas da CPU
  fora do caminho segurado são ~900/s, então o rastreamento em si não aparece; a memória do cache de buffers continua por medir.

**D2. Alcance escrito provado pelo programa.**
1. `GlobalMemoryToStorageBufferPass` calcula, por descritor, o intervalo de offsets de escrita `[w_ini, w_fim)` e o de leitura, relativo
   ao ponteiro, ou **ilimitado**. Análise de intervalo sobre o endereço baixo, sem estouro em `u32` (estourou: ilimitado):
   imediato; `IAdd32`; multiplicação e deslocamento por imediato; `BitwiseAnd32` com máscara imediata; `ShiftRightLogical32` e
   `BitFieldUExtract` com imediatos; valor vindo de carga de 8 ou 16 bits; `SelectU32` e `Phi` pelo envelope (ciclo: ilimitado);
   id local de invocação limitado pelo tamanho do grupo. Qualquer outro opcode, offset negativo, ponteiro que aparece mais de uma vez ou
   acesso com vários candidatos (`native_runtime_bounds`): ilimitado. A largura do acesso entra no fim. `JoinStorageInfo` une pelo envelope.
2. `StorageBufferDescriptor` ganha os dois intervalos; `Binding` ganha a subfaixa escrita. `NativeStorageBinding`: se leitura e escrita
   são limitadas, a janela ligada é `min(alcance contíguo, maior fim)`; se a escrita é limitada, `MarkWrittenBuffer` recebe só
   `[w_ini, w_fim)` cortado à janela. Ilimitado: comportamento de hoje, contado (`native storage write reach unbounded`) e com uma linha
   de log **por programa**, na construção, dizendo o opcode que impediu a prova. Ramo NVN intacto.
3. **Passo 0, antes de usar o resultado:** só a análise e a linha por programa. Uma rodada do FE e uma do Ocarina dizem se os programas
   quentes têm escrita limitada. Se o do FE for ilimitado por índice vindo do id global, acrescenta-se o símbolo da grade do dispatch
   (limite conhecido no QMD); se for por dado lido, D2 não alcança e abre-se o item C (faixa relatada pelo shader), com desenho próprio.
- **Risco:** uma prova errada deixa escrita da GPU sem marca, em silêncio. Mitigação: regra conservadora (só o que está na lista prova),
  testes do IR por opcode com acesso no último byte, e mutações (ignorar a largura; tratar ilimitado como limitado; ignorar um ramo do
  `Phi`; somar sem checar estouro). O cache de pipelines em disco: conferir se guarda `Info` ou retraduz (se guarda, versão nova).

**Medida que separa R de W (experimento declarado; chaves apagadas depois do A/B):** `EDEN_NATIVE_SSBO_READ_CAP_MIB` e
`EDEN_NATIVE_SSBO_WRITE_CAP_MIB`, lidas uma vez, impressas na linha de políticas, com contador de corte. Substituem o braço único de
32 MiB proposto em 7.9.8, que cortaria o lido e quase não tocaria os 34 MiB escritos. No mesmo build de D1, FE com
`EDEN_BACK_THREAD_STATS=1`: (a) sem chave; (b) leitura a 8 MiB; (c) escrita a 8 MiB. (a) contra (b) mede o que sobrou de R depois de D1;
(a) contra (c) mede W, com as seguradas/s de cada braço. Um perfil do Visual Studio **sem** `EDEN_BACK_THREAD_STATS` fecha F3.
Acrescentar ao relatório a contagem de bindings nativos escritos e lidos, separados (fecha a hipótese de F1).
**Do perfil (F6, F7), sem build novo (feito em F9, menos o nome do mutex e a memória do pai):** a mesma captura aberta em "Abrir detalhes", vista de chamadores, para `memset_repstos`,
`GpuToCpuAddress` e `RtlBackoff`, e a lista de funções da thread do jogo mais ocupada. Fecha as três atribuições que hoje são hipótese
(o `memset` é o `Track`; de onde vem o `GpuToCpuAddress`; qual lock gira no `RtlBackoff`). A captura de F6/F7 é de uma partida sem
stats: os números dela não se comparam com as porcentagens dos relatórios de `EDEN_BACK_THREAD_STATS`.

**Fora deste desenho, com destino:** limitar o passeio contíguo à registração do jogo (F4) resolve a coalescência declarada em 7.9.2
e o crescimento do buffer do host entre pools; pede um mapa de intervalos próprio no SVC (os blocos do kernel fundem vizinhos) e
tradução de endereço de dispositivo para o do processo. Candidato a 7.9.10 se a memória medida pedir. F5 é item localizado.

**Ordem:** (1) D1 + chaves de medida + contadores separados, um build; (2) passo 0 de D2 no mesmo build se couber; (3) D2 conforme o
passo 0. **Aceite:** FE dentro de 5% dos 10,85 µs de trás por draw de antes do lote, duas rodadas alternadas por braço; Ocarina com a
tela de título inteira e zero recortes; Bananza sem regressão demonstrada. **O que derrubaria:** D1 com resposta diferente da plana em
qualquer semente; `stage buffers` não voltar com D1 (F2 seria correlação sem causa); braço (c) sem ganho (W não seria o alcance escrito);
divergência de dado com D2 ligado.
**Não compila na nuvem:** `buffer_cache.h` (templates), `vk_*`, `core/memory.cpp`. Compilam: `usage_tracker.h`, `word_manager.h`,
`memory_tracker_base.h`, o passe do IR.

#### 7.9.9 Rascunho (segunda versão, em etapas): o custo do binding nativo deixa de crescer com o tamanho ligado (planejador, 2026-11-10; classe contrato; espera revisão)

Substitui a primeira versão do 7.9.9. Ela e as evidências F1 a F9 estão, sem mudança de texto, em
`history/gpu-contract-inventory-record.md`; uma citação antiga a "7.9.9 F<n>" vale lá. Lido e medido sobre `9344ef9`.

**O que se sabe.**

| Fato | Grau | Evidência |
| --- | --- | --- |
| FE na praça: pai `c95aa82` 20,0–21,5 FPS; `dd4242c` ~11 FPS, estável; com stats, 10,8 µs de trás por draw contra 20–27 µs | medido, uma partida por braço | F8, 7.9.8 |
| Cada draw gráfico liga leituras de ~270 MiB (~22 mil bindings/s); cada dispatch de compute liga uma escrita de ~34 MiB | medido | F1 |
| **R (leitura):** 42,6% da CPU da trás em duas estruturas que cobram pelo tamanho da faixa: `WordManager::ForEachModifiedRange` 27,2% (de `SynchronizeBuffer`) e `UsageTracker::Track` 15,5% (de `Buffer::MarkUsage`; o `memset` vem todo dele). O custo está nos draws gráficos; o compute tem 9,5% | medido, duas capturas do perfil, diferença ≤ 1 ponto | F6, F9 |
| **W (escrita):** uma escrita da CPU do jogo é segurada quando a página está marcada como modificada pela GPU (`BufferCache::OnCPUWrite`: `memory_tracker.IsRegionGpuModified` verdadeiro devolve `true`). O binding escrito de 34 MiB marca o pool inteiro | verificado em `buffer_cache.h`, `OnCPUWrite`, sobre `9344ef9` | — |
| W em números: peças seguradas por quadro ~49 mil no pai, ~490 mil no `dd4242c`; uma thread do jogo gasta 22,1% da CPU em `HandleRasterizerWrite` sem stats; `RtlBackoff` vem todo de `std::mutex` disputado (`_Mtx_unlock` acordando quem espera) | medido | F8, F9, captura de 2026-11-10 |
| Memória do processo: 5.003 MB no pai, 5.436 MB no `dd4242c` (+434 MB) | medido, uma leitura por braço; memória de GPU não medida | capturas de 2026-11-09 e 2026-11-10 |
| `EDEN_BACK_THREAD_STATS` custa ≤ ~0,5 FPS no build saudável e mais no `dd4242c`; não é a causa | medido | F8 |
| `BufferCache::IsRegionGpuModified` (2,1% da trás) é uma consulta a `gpu_modified_ranges` por peça segurada aplicada: é custo de W, não cresce com a faixa. **Retira** a hipótese de F9 | verificado em `buffer_cache.h` | — |
| Qual mutex as threads do jogo disputam | hipótese: o do cache de buffers | F3, F9 |
| Contador `buffer downloads queued` sai perto de 2⁶⁴: defeito à parte (item localizado, fora daqui) | medido | F5 |

**Problema.** Dois custos crescem com o tamanho do binding e não com o que aconteceu na memória: (R) a contabilidade por draw
percorre a faixa inteira mesmo limpa; (W) a marca de escrita cobre o pool inteiro e segura as escritas da CPU do jogo nele.
O alcance largo do 7.9.2 fica: sem teto por custo (7.9-B2).

**Etapas. Cada uma é um prompt; a seguinte só se abre pela tabela de decisão.**

| Etapa | O que é | Muda comportamento? |
| --- | --- | --- |
| E1-A | `WordManager`: sair cedo de gerenciador sem página suja | não (mesma resposta) |
| E1-B | `UsageTracker`: miolo da faixa num resumo de um bit por palavra | não (mesma resposta) |
| E1-C | chaves de medida e contagem separada de bindings | só com a chave definida |
| E2 | alcance escrito provado no shader, primeiro só análise e log | não no passo 0 |

##### E1-A. `WordManager`: gerenciador sem página suja sai em O(1)

- **Arquivo:** `src/video_core/buffer_cache/word_manager.h`. Nenhum outro arquivo de produção.
- **Estado novo:** um membro `bool cpu_hint = true;` no `WordManager`.
- **Invariante I1:** `cpu_hint == false` implica que **todas** as palavras de `Span(Type::CPU)` e de `Span(Type::Untracked)` são
  zero. `true` não promete nada (é o valor seguro).
- **Onde ligar (`cpu_hint = true`), sem condição sobre a máscara:**
  1. em `ChangeRegionState`, quando `enable` e `type` é `CPU` ou `CachedCPU` (são as linhas que fazem `|= mask` em
     `state_words` e `untracked_words`);
  2. em `FlushCachedWrites` (faz `|= cached_bits` em `untracked_words` e `cpu_words`).
  O construtor já deixa `true` pelo valor inicial. Não há outro ponto que ligue bit nessas duas faixas (verificado: `grep` das
  atribuições em `word_manager.h`; `memory_tracker_base.h` não toca `heap` nem `Span`).
- **Saída cedo:** primeira instrução de `ForEachModifiedRange`: `if (clear && type == Type::CPU && !cpu_hint) return;`.
- **Onde desligar:** só no fim de `ForEachModifiedRange`, quando `clear && type == Type::CPU`: faz o OU de **todas** as
  `num_words` palavras de `CPU` e de `Untracked` (não só as da faixa pedida) e grava `cpu_hint = (ou != 0)`.
- **Por que a resposta é a mesma (verificado por leitura):** com as duas palavras em zero, o corpo por palavra de
  `ForEachModifiedRange(CPU, clear)` calcula `word == 0`, `CollectChangedRanges` não acrescenta faixa (`untracked & mask == 0`), os
  três `&= ~...` não mudam nada e `IteratePages(0)` não chama `func`.
- **Dono, thread e lifetime:** o `cpu_hint` só é lido e escrito dentro das funções do `WordManager` que já leem e escrevem as
  palavras; vale a mesma sincronização delas. Nenhum lock novo, nenhum acesso novo entre threads.
- **Não fazer:** máscara por palavra, mudança em `IterateWords`, mudança em `memory_tracker_base.h`, saída cedo para outro `type`
  ou para `clear == false`.
- **Teste novo** (em `src/tests/video_core/memory_tracker.cpp`, **antes** do caso `DeviceMemoryManager`, para o
  `tools/memory-tracker-harness` pegar): dois `WordManager` do mesmo tipo e endereço, cada um com o seu rastreador falso.
  Sequência aleatória com sementes fixas das operações que `memory_tracker_base.h` usa (`ChangeRegionState` com cada `Type` e
  `enable`, `ForEachModifiedRange` com `CPU`/`GPU`/`CachedCPU` e `clear` sim/não, `FlushCachedWrites`, `IsRegionModified`,
  `ModifiedRegion`), com faixas dentro, na borda e além do gerenciador. No gerenciador de **referência**, o teste grava
  `cpu_hint = true` antes de cada chamada: isso força o caminho antigo. Depois de cada operação, exige iguais: as faixas emitidas,
  os valores devolvidos, a lista de chamadas ao rastreador e o `heap` inteiro. Exige também que a saída cedo tenha acontecido pelo
  menos uma vez (senão o teste não prova nada).
- **Mutações (cada uma tem de derrubar o caso por asserção):** não ligar em `ChangeRegionState` para `CPU`; idem para
  `CachedCPU`; não ligar em `FlushCachedWrites`; recalcular sem as palavras `Untracked`; recalcular só sobre a faixa pedida; sair
  cedo sem olhar o `type`. **Não usar** "sair cedo sem olhar `clear`": é mutante equivalente (sem bit de CPU não há faixa a emitir).
- **Efeito esperado (medido em protótipo fora do repositório, g++ -O2, 20 mil chamadas, duas rodadas, uma máquina):**
  `ForEachUploadRange` sobre faixa limpa: 270 MiB de 8,2–9,2 µs para 0,34–0,35 µs; 34 MiB de 1,0 para 0,07–0,08 µs. Só pular a
  palavra limpa, sem o estado, deu 3,5 µs: por isso o `bool`.
- **Custo com a faixa suja ou sem binding largo:** uma leitura do `bool` por gerenciador visitado e, nos gerenciadores que
  entraram no caminho lento, 32 leituras a mais no fim.

##### E1-B. `UsageTracker`: o miolo vira um bit por palavra

- **Arquivo:** `src/video_core/buffer_cache/usage_tracker.h`. Interface pública (`Track`, `IsUsed`, `Reset`) e contrato do
  comentário do topo não mudam.
- **Estado novo:** `std::vector<u64> full;` com um bit por palavra de `pages` (tamanho `(num_pages >> 6) + 1`).
- **Invariante I2:** o bloco `b` da palavra `w` está em uso se o bit `w` de `full` está ligado **ou** o bit de `b` em `pages[w]`
  está ligado.
- **Ajudantes privados:** `IsFull(w)`; `SetFull(ini, fim)` e `AnyFull(ini, fim)` sobre o intervalo de palavras `[ini, fim)`, vazios
  quando `ini >= fim`.
- **`Track`:** igual a hoje, menos o `std::fill` do miolo, que vira `SetFull(first + 1, last)`. As palavras `first` e `last`
  continuam recebendo a máscara em `pages`. A memória das 16 faixas recentes e `dirty_begin`/`dirty_end` não mudam.
- **`IsUsed`:** onde hoje testa `pages[first]` com a máscara, testa antes `IsFull(first)`; antes do laço do miolo, devolve `true`
  se `AnyFull(first + 1, last)` ou `IsFull(last)`; o laço e o teste de `pages[last]` ficam. No caso `first == last`:
  `IsFull(first) || (pages[first] & first_mask & last_mask) != 0`.
- **`Reset`:** dentro do `if (dirty_begin < dirty_end)` existente, zera também `full` de `dirty_begin >> 6` até
  `((dirty_end - 1) >> 6)` inclusive.
- **Dono, thread e lifetime:** não muda (o `full` vive e morre com `pages`).
- **Não fazer:** mudar a granularidade de 64 B, a memória recente, quem chama `MarkUsage`, nem um terceiro nível.
- **Teste novo** (em `src/tests/video_core/upload_reorder.cpp`, que o `tools/upload-reorder-harness` roda): congele o
  `usage_tracker.h` de `9344ef9` como `src/tests/video_core/usage_tracker_flat.h`, classe `UsageTrackerFlat`, só para teste (o
  precedente é `usage_tracker_legacy.h`). Sequência aleatória com sementes fixas de `Track`, `IsUsed` e `Reset` nos dois, com
  extensões de zero a alguns MiB não múltiplas de 4 KiB e faixas pequenas, grandes, alinhadas a 4 KiB, sufixos até o fim e além da
  extensão. Cada `IsUsed` tem de dar igual; exija respostas `true` e `false` em quantidade (as duas acontecem).
- **Mutações:** `Reset` sem zerar `full`; `IsUsed` sem `IsFull(first)`; sem `IsFull(last)`; sem `AnyFull`; `SetFull(first + 1,
  last + 1)`; `SetFull(first, last)`.
- **Efeito esperado (protótipo fora do repositório, igual ao atual em 5,6 milhões de `IsUsed` com 40 sementes, também com
  ASan+UBSan):** `Track` sem acerto na memória recente: 270 MiB de 12,1 µs para 1,0 µs; 34 MiB de 1,5 para 0,13 µs. Rode o
  `tools/usage-tracker-bench` e relate.
- **Custo sempre presente:** um bit por 4 KiB de buffer a mais de memória; uma ou duas leituras de `full` por `IsUsed`.

##### E1-C. Medida: chaves de experimento e contagem separada (commits próprios; saem do lote sem prender E1-A e E1-B)

- **Chaves:** `EDEN_NATIVE_SSBO_READ_CAP_MIB` e `EDEN_NATIVE_SSBO_WRITE_CAP_MIB`, inteiro de 1 a 4095, lidas uma vez na
  construção do `BufferCache`. Valor inválido: `std::invalid_argument`, como `EDEN_QUERY_SEGMENT_VALUES`
  (`vk_query_cache.cpp`, construtor de `SamplesStreamer`). Com alguma definida, uma linha `LOG_INFO` com os dois valores.
- **Efeito:** em `NativeStorageBinding`, `wanted` passa a `min(wanted, teto)` do lado correspondente (`is_written` escolhe), antes
  do cálculo de `request`. Sem chave, nenhum caminho muda.
- **Parte pura, com teste:** leitura do texto e o `min`, em `storage_buffer_size.h`, com casos junto dos `[storage-ranges]`.
- **Contadores (sob `BackStats::Enabled()`):** bindings nativos escritos e lidos separados na linha `Native storage bindings`,
  e quantos bindings cada chave cortou.
- **Registro:** as duas chaves em `kObservedNames` (`core/policy_registry.h`) e em `docs/env-switches.md`, como experimento com
  destino: **apagar depois do A/B desta seção**.
- **Interferência declarada:** com teto, o binding volta a ser cortado como antes do 7.9 (o defeito do Ocarina). Só para medir
  no FE, que roda com 8 MiB no pai.
- **Pare se:** adaptar o `tools/storage-cache-harness` pedir mais que acrescentar o membro novo aos fakes.

##### Rodada no Windows depois da E1 e decisão

Build do `dev` com a E1; pai em `c95aa82`. Perfis novos no `vibeden.local.psd1`: `ssbo-r8` (`EDEN_BACK_THREAD_STATS=1` e
leitura a 8) e `ssbo-w8` (idem, escrita a 8).

1. `tests.exe` com os casos novos da E1-A e da E1-B.
2. FE na praça, `base`: pai e `dev`, duas rodadas alternadas; depois `ssbo-r8` e `ssbo-w8`, uma cada. Uma partida `play` do `dev`
   para o FPS sem stats.
3. Ocarina, tela de título inteira, zero linhas `native storage range clipped`, sem chave.
4. Bananza, `base`, contra o número do pai.

**Aceite da E1:** FE com tempo de trás por draw dentro de 5% do pai; Ocarina e Bananza como acima.

| Resultado no FE | Próximo |
| --- | --- |
| `dev` dentro de 5% do pai | 7.9 fecha sem E2; apagar as chaves; E2 fica como item aberto de coerência (problema A) |
| `dev` fora, `ssbo-w8` dentro | o resto é W: abrir E2 |
| `dev` e `ssbo-w8` fora, `ssbo-r8` dentro | sobrou custo de leitura: perfil novo (`DeviceContiguousSize` tinha 2,3%) e volta ao desenho |
| os três fora | perfil novo e volta ao desenho |

**Teto esperado da E1 (hipótese):** tirar os 42,6% leva os ~11 FPS a no máximo ~19; por isso a tabela já prevê a E2.

##### E2. Alcance escrito provado no shader (direção; ganha fechamento próprio se a tabela pedir)

- **Ideia:** em `GlobalMemoryToStorageBufferPass`, calcular por descritor o intervalo de offsets que o programa escreve, relativo
  ao ponteiro, ou "ilimitado". `MarkWrittenBuffer` passa a receber só esse intervalo; ilimitado fica como hoje, contado e com uma
  linha de log por programa dizendo o que impediu a prova.
- **Ponto de entrada (verificado sobre `9344ef9`):** `CollectStorageBuffers`, onde a instrução entra em `info.to_replace`; o
  offset é o de `StorageOffset` (endereço baixo mais imediato, menos o ponteiro alinhado). O ramo de vários candidatos
  (`native_runtime_bounds`) é sempre ilimitado.
- **Regras de prova, risco e mutações:** as da primeira versão (registro, "D2"), que continuam valendo como rascunho.
- **Passo 0:** só a análise e a linha por programa, sem usar o resultado. Uma rodada do FE diz se o programa quente tem escrita
  limitada. Se não tiver por depender de dado lido, a E2 não alcança e abre-se a faixa relatada pelo shader, com desenho próprio.
- **Risco principal:** prova errada deixa escrita da GPU sem marca, em silêncio. Só o que está na lista de regras prova.

**Fora deste desenho, com destino:** limitar o alcance à alocação que o jogo declara (`SetGpuMemoryAttribute`, F4): entra se a
memória medida pedir (+434 MB hoje, sem a de GPU); repetição de `MarkRegionAsGpuModified` sobre faixa já marcada: só se o perfil
depois da E1 mostrar; F5: item localizado.

**Não muda em nenhuma etapa:** o ramo NVN; o alcance do 7.9.2 sem chave; W1 e P0; quem segura qual lock.
**O que derrubaria:** resposta diferente da referência em qualquer semente (E1-A, E1-B); `ForEachModifiedRange` e `Track`
continuarem no topo do perfil depois da E1 (R não seria a varredura); `ssbo-w8` sem ganho com `dev` fora do aceite (W não seria o
alcance escrito).
**Compilam na nuvem:** `word_manager.h`, `memory_tracker_base.h`, `usage_tracker.h`, `storage_buffer_size.h`, o passe do IR.
**Não compilam:** `buffer_cache.h` (templates), `vk_*`, `core/memory.cpp`.
**Pare se (todas as etapas):** aparecer leitura ou escrita do estado novo fora das funções listadas, acesso entre threads novo,
ou um ponto que ligue bit de `CPU`/`Untracked` fora dos dois citados na E1-A.
