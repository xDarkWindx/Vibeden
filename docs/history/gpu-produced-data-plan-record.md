# Registro de `gpu-produced-data-plan.md`

Seções movidas de `docs/gpu-produced-data-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/gpu-produced-data-plan.md on 2026-11-14 by the bulk rule of tools/docs-check (reports, reviews, requests and readings that were not the last two of their item) -->

### 13.12 Revisão do rascunho A3/A4 (revisor, 2026-11-08, árvore `f4672da`)

**Veredito: ajustar antes do fechamento; direção aceita para diagnóstico, sem liberar implementação pelo rascunho.**
Uma leitura histórica de buffers existentes, no dono e sem alimentar execução, é um primeiro consumidor útil de A3/A4.
Aceito explicitamente a captura síncrona e a restrição condicional do Composite nesse alcance, com as deixas abaixo.
Não é aceite da 4.2, da versão exata de comandos do guest, do terreno do Bananza ou de um executor geral.
Rodada única conforme AGENTS 2; somente leitura. A base recebida não muda os caminhos de fonte citados no rascunho.

#### Todos os bloqueantes

- **[B] B1 — split 2 tem consumidores de NI anteriores/alternativos à cópia para o ring.** A regra de 13.2/13.10
  “NI no split é observado no payload já copiado no ring” cobre o caminho `GpuSplit::MultiMethod`
  (`src/video_core/gpu_split.cpp:285-298`), mas não todos os caminhos que `DmaPusher::CallMultiMethod` escolhe.
  Em `dma_pusher.cpp:311-325`, FrontRunsMacros desvia para FrontCallMultiMethod antes de chegar ao MultiMethod
  normal de `:329`. Em Maxwell3D, parâmetros NI de macro são copiados para `fs.parameters` e podem executar a
  macro ali, retornando **sem** o payload original no ring (`engines/maxwell_3d.cpp:925-937`); o JIT/interpreter
  consome esse vetor em `:1048-1056`. Kepler também carrega os valores e os entrega às chamadas escalares da
  frente, que acumulam os parâmetros, em vez de enviar o NI original (`kepler_compute.cpp:454-465,472-480`).
  Mesmo no NI Maxwell que termina em `split.MultiMethod`, a frente pode ler o span em `:960-972` antes do memcpy
  posterior em `:1014`. Com C2/C3 mutável, os valores da primeira leitura não estão provados pelos da segunda.
  **Consequência:** só instrumentar o memcpy do ring pode omitir parâmetros consumidos ou atestar igualdade usando
  valores diferentes dos que alimentaram o estado/macro da frente. Isso viola a observação da carga efetiva exigida
  em 13.1/13.2; não é resolvido pelo limite de C5/C6 (que exclui releituras internas, não esses argumentos de entrada).
  **Para fechar:** definir a evidência para cada rota real em split 0/1/2: observar a cópia/carga efetivamente usada
  por aquele consumidor, ou marcar sua observação explicitamente indisponível, preservando a fonte de execução.
  Não criar outra releitura do guest como prova nem supor que as escritas emitidas pela macro são seu payload de
  entrada. O teste de NI precisa alcançar FrontRunsMacros/FrontCallMultiMethod reais, incluindo macro que termina
  no lote, parâmetros que atravessam entradas e span que muda entre leitura da frente e cópia do ring. Mutação que
  atribua ao primeiro consumidor os bytes da segunda leitura deve falhar. O fechamento decide quais rotas observar
  e quais limitar; não se escolhe aqui uma implementação de hook.

#### Respostas a 13.11 e deixas para o fechamento

1. **[D] Corte/prefixo: sim, para a garantia limitada proposta, condicionado a B1.**
   O marcador depois do bind/pré-prefixo e antes dos métodos está alinhado com `control/scheduler.cpp:19-48` e
   `dma_pusher.cpp:121-164`. Push solta `scheduling_guard` antes de DispatchCalls (`scheduler.cpp:35-48`);
   não há motivo para adquirir esse guard novo no callback de captura. Consulta posterior ao marcador evita o
   falso negativo da primeira escrita ainda na fila. Não achei outro produtor **de buffer gravado** que o texto
   declare incorretamente concluído: ele já exclui sinks, draws adiados, produtores fora da cobertura e dependências
   não identificadas. Manter essa separação: `EngineInterface::ConsumeSink` só materializa quando chamado
   (`engine_interface.h:41-45`) e DrawDeferred depende de outro método (`maxwell_3d.cpp:346-351`). Não consumi-los
   para obter uma referência aparentemente mais completa. Binding/MarkWrittenBuffer não vira prova de execução.

2. **[D] Captura síncrona: aceita como ensaio histórico opt-in, não como equivalência de execução.**
   `Scheduler::Flush` devolve o tick da submissão (`renderer_vulkan/vk_scheduler.cpp:61-65,387-394`); consumir o
   Call no ring não basta. Esperar esse tick, invalidar staging e copiar bytes próprios é uma sequência adequada.
   O submit extra efetivamente chama ResetCounter (`vk_scheduler.cpp:469-471`), cujo reset/abandono está em
   `vk_query_cache.cpp:198-211`; declarar essa perturbação é necessário e o rascunho o faz. Não bloqueio esta fatia
   à espera do conserto 7.5, mas comparações visuais/pacing não podem ser causalidade nem equivalência. A ordem
   de captura pré-SafeRead é útil porque o SafeRead pode baixar dados (`core/guest_memory.h:127-144`).

3. **[D] Mapa/lifetime: direção suficiente para fechar, com fronteiras operacionais a explicitar.**
   Map/MapSparse/Unmap são as entradas de mutação das tabelas lidas (`memory_manager.cpp:218-248`); ambas as
   tabelas/páginas grandes passam por elas. Views nativas compartilham o mesmo objeto gmmu
   (`nvhost_as_gpu.cpp:317-323`): a guarda deve pertencer ao **MemoryManager**, não ao fd/view. Não achei outro
   mutador público das tabelas que escape ao recorte. A geração no início da mutação não substitui a guarda.
   Preservar mapa → cache, try-lock de mapa e soltura antes do submit/poll; callbacks de Unmap passam por textura
   e buffer (`vk_rasterizer.cpp:1116-1134`). O baseline de submissão precisa da guarda na leitura dos bytes e da
   geração, com escopo curto em `nvhost_gpu.cpp:395-408`.
   **Janela após Ready:** em C2/C3, o span legado só é adquirido depois que a captura retorna
   (`dma_pusher.cpp:156-163`; `guest_memory.h:160-165`) e pode continuar apontando para guest mutável. Materializar
   a regra já declarada de invalidação por remap também entre o resultado e a observação/comparação do parser;
   remap nessa janela deve produzir identidade limitada/stale, não uma diferença conclusiva entre origens tratadas
   como iguais. Testar remap depois de Ready e durante ProcessCommands, além de depois do tick, sem introduzir
   proteção global das leituras legadas ou outra fonte de execução.
   A retenção por alocação, não por BufferId/slot, é necessária: JoinOverlap chama DeleteBuffer
   (`buffer_cache.h:1894-1914`) e o slot é apagado em `:2385-2387`. Deferred staging bloqueia seu reuso
   (`vk_staging_buffer_pool.cpp:243-258`); FreeDeferred o libera para coleta futura (`:112-121`). Quarentena deve
   continuar contando no teto de uma captura mesmo após terminal CPU, inclusive stop/restart do split. Não achei
   uma liberação adicional que exija outro mecanismo além da retenção prevista; conferir o diff de GC, join,
   destruição e falha de submit, não apenas o caminho feliz. Finish/WaitIdle no teardown não são waits canceláveis
   de 250 ms, como o texto já distingue; device lost não ganha recuperação fictícia.

4. **[D] Composite/A/M/G/dependência: restrições explícitas e aceitáveis nesse alcance condicional.**
   `gpu.cpp:415-436` ainda registra Composite em ações que podem executar sob guard de syncpoint
   (`host1x/syncpoint_manager.cpp:21-24,80-86`). O rascunho não acrescenta registro, enqueue nem espera ali;
   apenas flag/cancelamento de contexto não autoriza usar backend nessa thread. A ausência de warnings em 7.8
   não vira exclusão mútua. Aceito o mesmo limite de ownership já registrado, sem exigir conserto preventivo do
   Composite nesta fatia. O hook de contaminação deve invalidar o resumo daquela sessão, inclusive resultados
   Ready anteriores, sem depender de uma próxima amostra; logs já emitidos precisam de revogação identificável
   pela sessão. Não li evidência de acesso novo necessariamente fora do dono no mecanismo proposto.
   `AMG-not-proven`, cobertura desconhecida/overflow, pending-engine-work e limited-dependency impedem transformar
   igualdade em saúde/exatidão do guest; essas condições precisam constar também no resumo agregado, não só no
   detalhe opcional. A identificação de release deve distinguir origem conhecida de valor apenas observado.

5. **[D] Testes: alcançam os contratos certos, mas completar a rota de B1.**
   Receita usada pela produção + pusher/puller reais + transporte real são adequados; não aceitar só os 29 casos
   do modelo nem um parser duplicado. Para um NI só copiado no ring, observar antes de Commit evita reuso do
   espaço pelo consumidor (`gpu_split.cpp:296-298,430-437`); isso não estende a prova às rotas de B1.
   Acrescentar às falhas dirigidas: remap após Ready, cancelamento vencendo entre preenchimento dos bytes e
   publicação terminal, falha depois de gravar a cópia e antes de obter tick, e fonte removida por JoinOverlap/GC
   enquanto a cópia cancelada continua em voo. No teste de falta de timeline, `Refresh` é no-op, mas o WaitThread
   atualiza o tick (`vk_master_semaphore.cpp:62-65,330-350`); o fake não pode exigir Refresh como único produtor
   de conclusão. Nenhum código/teste executado nesta revisão.

6. **[D] Custo/tetos: verificáveis no diff e na implementação, com duas qualificações.**
   Além dos pontos listados em 13.9, auditar o custo desligado do pin/retirada em DeleteBuffer e da coleta de
   quarentena/lifecycle; não introduzir lookup/refcount/alocação sempre ligados para sustentar capturas desligadas.
   Não há razão para instrumentação nova por palavra no parser normal; a especialização selecionada uma vez
   deve preservar a receita comum. Os limites de entrada, taxa, ledger e amostras são verificáveis, mas **64 KiB
   limita a cópia, não o tamanho da alocação-fonte retida**. Medir/limitar ou declarar separadamente bytes pinados
   e metadados por canal/pedido/relato; “canais vistos na sessão” não é teto numérico
   (`gpu.cpp:118-136` aloca IDs crescentes, ReleaseChannel em `:149-150` não remove canais). Se usar registros já
   existentes, não chamar seu crescimento preexistente de custo limitado novo do diagnóstico; se criar novos,
   fechar teto/overflow explícitos, sem converter canal desconhecido em ausência de trabalho.
   Os **250 ms** precisam limitar a espera/publicação do pedido, não só o loop depois do submit: incluir atraso
   na fila, contenção antes do poll e rota em linha. Em particular, não prometer preempção de um mutex bloqueante
   ou de chamada Vulkan; explicitar aquisição/admissão e o alcance cooperativo do orçamento. Sem split, o leitor
   é o próprio dono, e uma CV externa não o retira de uma chamada bloqueante. O teste deve diferenciar timeout
   CPU de término/liberação GPU. Não constatei uma inversão de trava nova além desses cuidados a conferir.

**Encaminhamento:** o planejador confere B1 e cada [D], incorpora ou descarta com evidência e fecha o desenho.
Retorno antes de codar só nos gatilhos de AGENTS 2 (contestação de [B] ou mecanismo/dono/thread/contrato/escopo novo),
sem segunda rodada geral do mesmo rascunho. Nenhuma implementação autorizada por este parecer.

**Verificação/limites:** somente leitura de AGENTS, handoff, 13.1–13.11 e arquitetura 2.2; fontes de submissão/pusher,
rotas NI/front macros, ring, scheduler de canais/Vulkan, tabelas de memória/views, buffer lookup/copy/join/delete,
staging/invalidação, master semaphore, GPU thread/stop, renderer/rasterizer e callbacks de Composite/syncpoint.
A suspeita concreta que motivou leitura adicional foi o desvio FrontRunsMacros antes do memcpy NI; a rota encontrada
fundamenta B1, sem sonda executável. Sem harnesses, mutantes, compilação, MSVC, jogo, A/B ou nova consulta externa.
Só documentação alterada; `git diff --check` limpo. Windows, após fechamento/implementação, mantém os gates de 13.10
(com cobertura efetiva, ramo não coerente e lifecycle), incluindo o custo desligado e a interferência opt-in separados.

### 13.16 Entrega A3/A4 (codador, 2026-11-08; base `489357f`)

**Implementado pelo fechamento 13.13/13.15; não libera a correção da 4.2.** O token explícito
`EDEN_LIST_DIAG=cmd` ativa uma referência histórica privada de command list Vulkan/nativa; `=1` e `list`
continuam sem ativá-la. A fonte executada permanece C1/SafeRead/UnsafeRead. Nenhuma troca do reset de 7.5,
política de precisão/fence ou código do K1 foi implementada nesta entrega.

**Ligação verificada por leitura e pelos testes descritos abaixo** (caminhos relativos a `src/video_core/`):

- `list_diag/cmd.h`: identidade de sessão/época/canal/AS/submissão/entrada/retomada, admissão limitada,
  terminal único sob mutex/CV, receita `Capture` compartilhada com a produção e observação por palavra.
  Limites: 64 KiB, uma captura incluindo quarentena, 1/s com burst 2, 250 ms cooperativos,
  1024 evidências/dependências combinadas e 128 canais. Evidências são reservadas na inicialização;
  detalhes de diferenças usam array fixo, com teto de 16 por sessão. Erro de inicialização é anunciado.
- `dma_pusher.cpp`: captura antes de construir SafeRead, comparação dos valores escalares já carregados,
  fechamento somente do prefixo consumido e nova tentativa no sufixo após acquire. Cabeçalho, argumento,
  parâmetro de macro e NI têm classes distintas. Prefetch HLE e entradas vazias não capturam.
  Falha recuperável do diagnóstico termina/desabilita a captura e conserva a execução legada.
- `gpu_split.cpp:284`: NI direto observa a cópia existente do ring antes de Commit. Maxwell/Kepler via
  FrontCallMultiMethod e NI do puller são `front-consumed`; NI sem split é `no-split`.
  **Nenhuma rota adicional fora dessas foi encontrada nesta execução.** `unclassified` existe como motivo
  indisponível e tem caso negativo; não houve rota promovida a observada sem prova.
- `gpu_split.cpp`: `TryCommandCapture` verifica capacidade incluindo Wrap sem espera por espaço e publica
  imediatamente o Call. O loop instrumentado registra posição antes de Execute; o loop desligado é outra
  especialização. Stop fecha/cancela pedidos antes do drain/join; Calls descartados perdem suas referências
  depois do join. `gpu_thread.cpp:186` cancela antes de unir a GPU e solta referências CPU depois.
- `memory_manager.cpp:43,223,232,244` e `memory_manager.h:184`: guarda instalada somente na criação do AS
  com cmd ligado; Map/MapSparse/Unmap têm exclusividade integral. A captura tenta guarda compartilhada,
  depois cache, e solta ambas antes de submit/poll. Geração é conferida após tick e durante/finalizando
  o parser. `nvhost_gpu.cpp` registra geração da submissão sob a mesma guarda; AS sem guarda é indisponível.
- `renderer_vulkan/vk_rasterizer.cpp:256,266`: consulta somente buffer registrado contendo a faixa
  traduzida contígua, staging deferred privado, CopyBuffer em ordem, barreira transfer-write → host-read,
  tick devolvido por Flush, polling de IsFree/Refresh, invalidação e vetor CPU próprio antes de Ready.
  O WaitThread existente também pode atualizar IsFree; Refresh não é tratado como conclusão por si.
- `buffer_cache/buffer_cache_base.h:237,246`, `buffer_cache.h:2384` e `vk_buffer_cache.h`:
  retenção pela identidade VkBuffer da alocação, sem ponteiro a slot. DeleteBuffer move uma fonte pinada
  para a retenção privada. Após a cópia, uma fonte removida volta ao **anel normal de aposentadoria**,
  preservando consumidores posteriores; não é destruída só porque o tick da captura terminou.
  Cancelamento/timeout não libera staging/fonte em voo. Coleta no dono em idle/fim de lote; tick desconhecido
  fica até Finish no destrutor, com cache/pool/device vivos. Bytes pinados são medidos separadamente de 64 KiB.
- Produtores: cópia/clear e MarkWrittenBuffer (`buffer_cache.h:280,314,1752`), com qualificação nos
  desfechos reais de draw/dispatch, independente de BackStats. A primeira qualificação é imutável:
  tentativa rejeitada, inclusive trabalho aninhado, não herda um sucesso posterior. Sinks/draws adiados
  dos canais conhecidos limitam a referência, sem ConsumeSink/DrawDeferred adicional.
- `engines/puller.cpp` registra o valor usado no predicado nativo e releases agendados no prefixo.
  Origem coincidente é identificada por AS/época/endereço/valor/posição; isso identifica um release
  **agendado**, sem provar causalidade ou conclusão GPU. `limited-dependency` permanece.
- `gpu.cpp:450`: divergência do Composite contamina a sessão, cancela capturas e emite revogação de todas
  as comparações anteriores. Mantém a restrição condicional de 7.8; não corrige nem previne aquela corrida.

**Relato e limites:** startup com commit, configuração e tetos; resumo com admissões/omissões, motivos NI,
classes/fontes, palavras indisponíveis admitidas, diferenças, bytes copiados/pinados, espera CPU e submits
extras. Resultados carregam `AMG-not-proven`, `limited-dependency`, cobertura de produtores limitada e
`occlusion-queries-perturbed`. Ausência de evidência não significa nenhum produtor. Igualdade completa
não é afirmada; referências nunca alimentam o parser. O timeout é cooperativo: não preempta mutex/API Vulkan.
Device lost conserva ReportLoss e tratamento fatal; não se promete recuperar o dispositivo.

**Verificado na nuvem, versão final:**

| Execução | Resultado |
| --- | --- |
| `tools/command-list-harness/run.sh` | **18 casos / 228 asserções** da receita e **10 / 74** da integração, em cada O2, TSan e ASan+UBSan, ordem fixa e sementes 11/12 |
| Integração | DmaPusher e GpuSplit reais; funções completas do puller extraídas sem alterar corpos. Memória, settings, engines e backend são colaboradores falsos. Step C1/C2/C3 cruza 4 KiB; acquire pausa/retoma sufixo; loop real inclui P1 antes do fetch e exclui P3; NI do puller/front/no-split; capacidade/Wrap/publicação; desligado sem captura; falha do callback preserva legado |
| Modelo anterior, entrada `gpu-contract-harness/run.sh 20 2` | **29 cenários**, três builds atendem às expectativas; sanitizers usam 2 aleatórios/1 forçado. Entrada agora chama também o novo harness (O2 nessa conferência da ligação) |
| `list-diag-harness/run.sh` | **135 casos**, 132 passam e 3 falham como esperado, nos três builds e dois grãos; O2 também sementes 11/12. Contagem usual 816390 asserções; ASan variou com instrumentação dos testes concorrentes |
| Mutações, executor comum | **29 mutantes distintos derrubados por asserção**; controles do executor **10/10**, controles sem mutação **0/27** nas primeiras rodadas e **0/28** após o caso desligado. Nenhum crash/exceção/build quebrado contado como kill |
| Compilação | GCC 14, Catch2 3.7.1; sintaxe das unidades reais listadas abaixo conferida com headers oficiais extraídos em /tmp; nenhum erro. Warning preexistente de nodiscard em método void de macro.h |

Mutações (número de casos que derrubaram): no-copy 1; wrong-tick 4; no-completion 3; no-invalidate 1;
no-map-validation 2; ready-after-cancel 3; free-incomplete 2; no-word-generation 1; no-slot-limit 2;
no-size-limit 1; no-ledger-limit 1; no-contamination 1; cross-owner-origin 1; no-allocation-pin 1;
no-normal-retirement 1; no-AMG-qualification 1; promote-rejected-prefix 1; no-class-count 1;
implicit-alias-cmd 1; puller-as-observed 1; front-as-observed 1; no-ring-observation 1;
no-immediate-publish 2; no-suffix-resume 1; reset-detail-budget 1; no-unknown-count 1;
stale-unprepared-final 2; stale-unprepared-word 1; capture-disabled 1. As deltas de aposentadoria,
qualificação aninhada, orçamento de detalhes e indisponibilidade foram repetidas após seus ajustes.

**Tentativas anteriores, não confundidas com o resultado final:** faltavam dependências e sudo; foram usados
Catch2/Boost/fmt e headers Vulkan/VMA/FFmpeg/X11 oficiais em /tmp, sem incorporá-los ao repositório.
A primeira conferência encontrou tipo errado do mutex do cache (recursive_mutex), corrigido antes do aceite.
Uma rodada de mutações misturou cópia anterior do header com teste posterior e foi recusada por build/exceção;
a rodada estável substituiu-a. LSan falha sob ptrace neste executor: ASan+UBSan finais usam
`detect_leaks=0`; **detecção de leaks não foi validada**. Nenhuma outra modalidade sanitizer foi desligada.

**Custo desligado (verificado por código/objeto; não medido em jogo):** há testes do bit por fetch/receita,
produtor, início/desfecho de trabalho e bind; ponteiro da guarda nos mutadores; teste do pin em DeleteBuffer
e do contexto de coleta por lote/idle. Há campos novos em canal/submissão/runtime e parâmetros extras no NI.
Não há lookup/refcount de pin, lock de mapa, staging ou readback com cmd desligado. Objeto O2 real:
`ProcessCommandsImpl<false>` e `BackLoopImpl<false>` sem referências a CmdDiag; não há serial diagnóstico
por palavra/entrada nesses loops. Isso não mede o custo dos demais hooks, layout ou branches. Ligado,
instrumenta o parser e produtores mesmo quando o orçamento omite a captura; cada captura acrescenta
submit/barreiras/cópia/espera, e pode acrescentar retenção de uma alocação inteira, maior que a cópia.

**Não executado / gates de Windows:** sem build completo/ligação do emulador, MSVC, Vulkan real, jogo ou A/B.
A conferência `-fsyntax-only` abrangeu `dma_pusher.cpp`, `engines/puller.cpp`, `gpu_split.cpp`,
`gpu_thread.cpp`, `gpu.cpp`, `memory_manager.cpp`, `list_diag.cpp`, `nvhost_gpu.cpp` e
`vk_rasterizer.cpp` (incluindo os templates de buffer cache). Isso não substitui o build do usuário.
`tests.exe "[cmd-diag]"` deve exercitar os 18 casos puros; a integração com colaboradores falsos é do
runner Linux, não um teste Vulkan do alvo Windows. Permanecem sem execução real: remap/GC/JoinOverlap
com cópia pendente, falhas parciais de gravação/submit, caminho sem timeline, memória não coerente,
front macros Maxwell/Kepler reais e a interferência das queries. Não atribuir essa cobertura aos fakes.

Próximo passo: revisão do diff pelo fechamento; build MSVC; Bananza com command list comprovada nos
contadores, desligado/ligado no mesmo save/câmera, logs -Pack/.info, retomada se ocorrer, parar/carregar
outra partida e split 0/1/2. Cena sem referência comparável é cobertura ausente. FE mede custo desligado
na próxima rodada conjunta; Bananza mede cobertura/interferência opt-in separadamente, método/ruído de
AGENTS 7. Não exigir os três jogos por hábito. 7.5 e a liberação da 4.2 continuam pendentes.

### 13.17 Conferência do planejador (2026-11-08, árvore `06e53db`, só leitura)

Fiel a 13.13/13.15 pelo relato e pelo diff: lista positiva de rotas (só a cópia do ring observada; puller, frente e
sem split indisponíveis; `unclassified` existe com caso negativo), guarda no `MemoryManager` só com `cmd` ligado,
retenção por alocação, cancelamento antes do join, contaminação pelo `Composite`. Contagens coerentes (18/228 e 10/74
por build; 29 mutantes, controle 0/28). Não repeti harness.

**Ponto para a validação (não bloqueia o diff):** o relato declara que, com `cmd` desligado, ficam testes de bit por
fetch/receita, produtor, início/desfecho de trabalho, bind, o ponteiro da guarda nos mutadores do mapa e o pin em
`DeleteBuffer`, além de campos novos e parâmetros extras no NI. Vários estão no caminho quente (receita por palavra,
desfecho por draw). Pelo AGENTS 5.10, isso pede **A/B com `cmd` desligado** contra o pai (`489357f`), FE no ponto de
medida, além da rodada funcional com `EDEN_LIST_DIAG=cmd` no Bananza. O LSan não validado fica registrado como limite.


### 13.18 Revisão do diff A3/A4 `0bd820e` (revisor, 2026-11-08, árvore `eb36db3`)

**Veredito: ajustar; dois [B], juntos abaixo.** Comparação com o fechamento 13.13/13.15, incluindo requisitos
herdados de 13.1–13.10, relato 13.16 e conferência 13.17. Não reabro a escolha de captura síncrona histórica,
a lista positiva de NI nem o ownership condicional de Composite. Referências de código relativas à raiz.
Todos os contraexemplos desta revisão são deduções por leitura, não falhas reproduzidas em Vulkan/jogo.

**Todos os bloqueantes desta parte:**

- **[B] B1 — faltam os testes exigidos das rotas reais de macros da frente.** 13.13 exige Maxwell/Kepler reais,
  macro que termina no lote e parâmetros atravessando entradas; 13.12 também exige a mudança do span entre os
  consumidores. `tools/command-list-harness/integration.cpp:112-119` passa NI de método **0x80** em um único span
  para engines falsas. Seus `FrontRunsMacros` só devolvem um bool, e `FrontCallMultiMethod` tem corpo vazio
  (`tools/command-list-harness/fakes/video_core/engines/maxwell_3d.h:9-13` e `kepler_compute.h:9-13`). Isso verifica
  a classificação no despacho real de DmaPusher, mas não alcança acumulação/execução de macro nem dois consumidores
  reais dos parâmetros (`src/video_core/engines/maxwell_3d.cpp:925-937,955-972`;
  `src/video_core/engines/kepler_compute.cpp:469-480`). O teste direto de NI ainda muda o span só **depois** do parse
  (`integration.cpp:103-110`), não entre consumidores. O limite está honestamente declarado em 13.16, mas é
  cobertura exigida pelo fechamento, não substituível por agendar um jogo no Windows.
  **Para encerrar:** acrescentar os casos integrados exigidos no alvo em que as rotas reais possam rodar; se não
  couberem no harness Linux, declarar e executar o teste no alvo adequado. Manter fake para hardware quando preciso,
  sem substituir os corpos cujo consumo se quer conferir. Verificar por asserção a indisponibilidade e a execução
  preservada nos casos de macro/continuação; a promoção indevida a observado deve derrubá-los. Não basta renomear
  o caso existente ou contar o mutante de despacho como cobertura desses corpos.

- **[B] B2 — Ready ainda pode ser publicado após os 250 ms.** O prazo do pedido inteiro/publicação é requisito
  de 13.13 item 6, inclusive sem split. A última conferência de prazo em `src/video_core/list_diag/cmd.h:284`
  ocorre **antes** de `Invalidate` e `Read`; depois há publicação Ready incondicional em `:290-294`.
  `Request::Terminal` só testa Pending (`:85-92`), não o prazo. Contraexemplo: tick termina antes do limite;
  invalidação/alocação/cópia CPU cruza o limite; ao retornar, o pedido ainda Pending vira Ready atrasado.
  Sem split, `src/video_core/dma_pusher.cpp:205-206` executa o callback em linha antes de Wait: não existe outro
  waiter que publique Timeout durante Read. Com split, depender de a frente ser escalonada para vencer essa
  disputa também não é garantia. O teste posterior de Expired desabilita novas admissões, mas não retira Ready
  desta observação (`dma_pusher.cpp:207-210`; `cmd.h:338-345`). O adaptador invalida e constrói um vetor nesse intervalo
  (`src/video_core/renderer_vulkan/vk_rasterizer.cpp:340-343`).
  **Para encerrar:** ao voltar dessas operações, recusar Ready vencido na transição terminal, inclusive na corrida
  com cancelamento/timeout, conservando o tratamento de recursos conforme conclusão GPU. Acrescentar caso da receita
  usada pela produção em que o prazo vence durante a preparação final dos bytes, incluindo chamada em linha, e
  mutação que retire essa proteção. Não se exige preempção de mutex/API Vulkan: a chamada pode demorar; o erro é
  anunciar sucesso vencido depois que ela retorna, em vez de aplicar o limite cooperativo de publicação.

**Conferido no restante do recorte, sem outro [B] encontrado:** lista positiva em DmaPusher e observação da cópia
já existente antes de Commit; fonte executada C1/C2/C3 preservada, sufixo com nova tentativa depois de acquire;
TryCommandCapture inclui Wrap e publica imediatamente; captura não consulta cache na frente nem usa ConsumeSink
para materializar a referência. Guarda por MemoryManager, ordem mapa → cache e soltura antes de submit/poll;
identidade na submissão e invalidação também durante/finalizando a comparação. Staging deferred, pin por VkBuffer,
fonte removida retorna à aposentadoria normal, quarentena conta no slot e tick desconhecido fica até teardown.
Cancelamento antes do join, Calls não iniciados limpos depois dele; GPUThread une o split antes de AfterJoin.
Não constatei UAF no caminho investigado de timeout; isso não é prova de execução Vulkan/lifetime global.

**[D] que permanecem para a entrega/validação:**

- **Custo desligado:** concordo com 13.17. Há hooks e campos novos no caminho comum; a especialização dos dois loops
  não mede o resto. A/B FE com cmd desligado contra `489357f`, método/ruído de AGENTS 7, além de Bananza opt-in para
  cobertura/interferência. Não declarar custo zero nem usar o custo do opt-in como medida do desligado.
- **Relato e cobertura:** contagens coerentes por leitura: 18 casos puros + 10 integração = 28; 29 entradas de
  mutação distintas. 0/27 é o controle anterior ao caso desligado, 0/28 o final. Os fakes verificam a receita,
  transporte/parser e contratos dos colaboradores, não gravação/barreiras Vulkan, fonte removida por GC real,
  memória não coerente, driver sem timeline nem macros reais (B1). LSan desligado segue limite explícito.
- **Prazo e métricas:** `wait_us` mede o trecho submit/poll do dono, não o tempo total bloqueado da frente nem toda
  a preparação do pedido (`cmd.h:270,282`; `vk_rasterizer.cpp:335-338`). O rótulo `cpu-wait-us` não deve ser usado
  sozinho para comprovar os 250 ms. Conservar a distinção entre terminal CPU e liberação GPU depois de B2.
- **Época e evidência:** o ledger de produtores conserva épocas antigas até o teto; o log individual mostra a época,
  mas a seleção por interseção não a filtra (`vk_rasterizer.cpp:310-318`). Tratar o histórico antigo como histórico,
  não como produtor provado do prefixo da época nova após stop/restart. Overflow limita a evidência da sessão;
  não prova ausência de produtores. Mantidas as qualificações AMG/dependência/queries e revogação por Composite.

**Verificação e motivo do aprofundamento:** exclusivamente leitura. A suspeita dos stubs vazios e de parâmetros
não exercitados motivou seguir os consumidores reais (B1); a frente poder sair por timeout enquanto o callback
continua motivou seguir terminal, retenção/join e o final da receita (B2). Não executei harness, compilação,
sonda, mutações, sanitizers, MSVC, Vulkan, jogo ou A/B, nem reconsultei fork externo. Resultados de 13.16 são do
codador, não reproduções desta revisão. `git diff --check` é só conferência documental. Retorno: delta de B1/B2
e do que sua correção tocar; os gates Windows/hardware continuam separados do aceite estático do diff.

