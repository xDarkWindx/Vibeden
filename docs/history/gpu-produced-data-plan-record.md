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


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.2 Mecanismo

**Etapa A, base (comum às duas formas):**
1. **Páginas escritas pela GPU** (`video_core/gpu_written_pages.h`, novo, puro): bits por página de 4 KiB do espaço de
   dispositivo (34 bits, `gpu_device_memory_manager.h`: 2^22 bits, 512 KiB), atômicos, **pegajosos na partida**
   (zerados no começo de cada sessão de emulação, nunca durante: a escrita que regrava uma página pode estar ainda na fila
   da trás quando a frente lê a lista). Escritor único: a trás, nos dois pontos onde o cache de buffers registra escrita
   da GPU (`BufferCache::MarkWrittenBuffer` e o espelho da cópia, os dois `gpu_modified_ranges.Add`). Leitor: a frente,
   sem trava (`relaxed`; a ordem vem da espera do passo 3). Segundo conjunto, também pegajoso: **páginas de command
   list** (a frente marca a página quando lê dela uma lista que caiu no passo 2).
2. **Frente, por entrada** (`DmaPusher::Step`, antes de escolher a fonte das palavras): a entrada toca página escrita
   pela GPU? Não: tudo como hoje (cópia da submissão ou leitura atual). Sim: nem a cópia da submissão nem a memória
   atual servem; vai para a etapa B (padrão) ou para o dreno.
3. **Reserva exata, o dreno** (o caminho lento do Lichii, `FlushGpuWrittenCommands`): `DrainBack` (sítio novo
   `DrainGpuWrittenList`), depois, com a trás parada, a frente usa o rasterizador (a exceção de `AGENTS.md` 4 depois de
   `DrainBack` completo): `FlushRegion` das páginas da entrada só no cache de buffers, e leitura `UnsafeRead`. Exato pela
   ordem: tudo o que foi mandado antes da entrada rodou e voltou.

**Etapa B, a forma rápida (padrão):**
4. **Cópia logo depois de quem escreve:** quando a trás marca escrita da GPU numa página de command list, ela registra
   um pedido de cópia daquela página para um staging de download, gravado logo depois do trabalho que escreve e submetido
   na hora (o `Nx2NoteListWrite`, `Nx2CopyListPages` e `SubmitNx2ListCopies` do Lichii). Por página: contador de
   escritas, a cópia viva com o tick e o contador da hora em que foi feita, e a cópia antiga só volta ao pool depois do
   tick dela (`IsFree`).
5. **Frente lê a cópia:** espera a trás chegar ao último escritor mandado (`WaitForWriters` do Lichii: espera de posição
   no ring, não dreno) e pergunta ao cache pela cópia da página, sob uma trava **só das cópias** (não a do cache): cópia
   do mesmo contador de escritas e com o tick livre → copia as palavras e segue; tick ainda na GPU → **o canal fica
   pendente** e a frente volta a ele quando o tick passa, sem prender os outros canais (`Pending` e `IsGpuTickDone` do
   Lichii); sem cópia válida (primeira vez da página, página também escrita por draws, contador diferente) → dreno
   (passo 3). Página escrita por draws pede a espera do último sync do host antes da leitura, como no Lichii
   (`NeedsSync`, `WaitForSync`).
6. Nada disso mexe na releitura de parâmetros de macro (continua opt-in, `EDEN_GPU_HIGH_PARTS=1` e
   `EDEN_NX2_MACRO_REFRESH`): com as palavras certas na entrada, as macros recebem os parâmetros certos de primeira e
   continuam na frente.

**Etapa C, depois da medida (fora deste desenho):** o que o Fritchii faz para a contagem de draw de macro 3D (marcadores
resolvidos na GPU, sem esperar a cópia) e o que o Lichii faz para o grid de compute (`TakeListGrid`). Entram só se a
medida da etapa B mostrar espera da frente acima da meta no Bananza.

### 15.3 Política, sinais e o que não muda

- **Política L4 nova** `gpu_written_lists = copy | drain | off` (`core/policy_registry.h`, `docs/env-switches.md`),
  padrão `copy`: `drain` é a reserva exata (passo 3 para toda entrada), `off` é o comportamento de hoje (para A/B e
  bissecção). Linha `[Policy] effective` como as outras.
- **Contadores** (nível básico do relatório, grupo novo `lists` se o básico não couber; `BackStats::Enabled()`):
  entradas em página escrita pela GPU por segundo, por caminho (cópia na hora, cópia pendente, dreno, sync), tempo de
  espera da frente por caminho, páginas de command list conhecidas, cópias por segundo e bytes. Uma linha de log por
  página de command list nova (limitada), e uma quando uma página passa a ser também escrita por draws.
- **Não muda:** a cópia da submissão para entradas fora de páginas escritas pela GPU (o caso do FE, esperado); a
  releitura de macro; o dono do cache de buffers (só a trás escreve nele; a frente só lê as cópias, sob a trava delas);
  o conjunto exato `gpu_modified_ranges` (os bits são um conjunto a mais, pegajoso, e não o substituem).
- **Limite declarado (Lichii também tem):** a primeira escrita da GPU numa página ainda na fila da trás quando a frente
  lê a lista não está marcada; essa leitura sai como hoje (velha), uma vez por página na partida. O Lichii cobre parte
  disso com `WaitForSyncedWriters` (espera até o último sync antes de decidir); entra aqui se o contador de "página
  marcada depois de lida" (diagnóstico, desligado por padrão) mostrar ocorrência.

### 15.4 Testes e medidas

- **Puro:** `gpu_written_pages.h` (marcar exatamente as páginas que a faixa toca, bordas de palavra de 64 bits, limite
  do espaço, zerar na sessão), ampliando o padrão do teste do Lichii (`src/tests/video_core/gpu_written_pages.cpp`).
  Regra de decisão da frente (fonte das palavras por estado da página: fora, cópia válida, pendente, sem cópia, escrita
  por draws) num cabeçalho puro com teste, como `front_method_class.h`. Mutações que derrubam cada ramo.
- **Harness:** o `cq-harness` ou um novo pequeno para a regra de decisão; o ciclo de vida das cópias (pedido, cópia,
  aposentadoria por tick) com relógio de ticks substituto, aproveitando a forma do `upload-staging-harness`.
- **Não compila na nuvem:** `dma_pusher.cpp`, `buffer_cache.h` (templates), `vk_rasterizer.cpp`, `gpu_split.cpp`:
  `msvc-check` e o build do usuário.
- **Windows (aceite):** Bananza no túnel, Fast, andando para os dois lados: chão certo e **sem lascas** com `copy` e com
  `drain`; sem chão com `off`. FPS de `copy` contra `drain` e contra a partida `131909`. FE na praça, `base`, com a
  âncora no mesmo dia: contador de entradas em página escrita pela GPU (esperado zero ou quase) e saldo. Ocarina andando:
  o contador (pode não ser zero: o Lichii cita Mario Kart e o Ocarina para `TakeListGrid`) e FPS.

### 15.6 Pontos para o revisor

- A leitura da frente sobre um conjunto que a trás escreve sem trava (bits `relaxed`): a ordem que importa vem da espera
  de posição do passo 5 ou do dreno; conferir que não há leitura da frente que dependa do bit sem uma das duas.
- A trava só das cópias tomada pela frente: dono e ordem contra a trava do cache (a trás grava a cópia com a do cache e
  depois toma a das cópias; a frente nunca toma a do cache).
- Lifetime do staging: cópia aposentada só depois do tick; o que acontece no fim da sessão e na troca de modo do split.
- Se `WaitForWriters` (posição do último escritor) cabe no nosso `GpuSplit` como espera de posição, sem virar dreno.

### 15.7 Parecer do desenho sobre `85b12b8` (revisor, 2026-11-14; caixa 34)

**Veredito:** bloqueado. [B] abertos: CL-B1, CL-B2, CL-B3, CL-B4. Todos os bloqueantes desta rodada estão abaixo.
Revisão do rascunho 15, com contexto 14/14.1 e requisitos ainda vigentes de 4.2/11; não é revisão de implementação.

**Direção aceita:** corrigir o consumidor no fetch atende à prioridade de compatibilidade do Bananza; manter as macros
na frente e preservar a saída do produtor são direções adequadas. Bits atômicos conservadores, ledger de cópias separado
e fallback no dono do cache cabem nos contratos de memória e sincronização de `architecture-plan.md` 2.2. O tamanho de
512 KiB por bitmap confere com os 34 bits de `MaxwellDeviceTraits`. A etapa C pode ficar fora. A etapa B pode ser padrão
se cumprir os contratos abaixo; trocar o nome do caminho para “exato” não é suficiente para cumprir esses contratos.

- **[B] CL-B1 — o filtro negativo ainda permite executar comando antigo.** (Verificado no desenho: 15.2 passos 1/2 e
  limite de 15.3.) A espera só acontece depois de achar o bit ligado. Intercalação permitida: frente envia P para uma
  página nunca escrita, trás ainda não executa P, frente lê bit 0 e consome o snapshot. A espera do passo 5 nunca é
  alcançada. `relaxed` não é por si o erro: uma espera/publicação anterior à decisão negativa precisa estabelecer a
  ordem; usar acquire no bit não faz um produtor ainda não executado aparecer. O modelo existente já tem
  `no_dependency` e `producer_after_wait_new_page` (`gpu-contract-harness/cases.cpp`); não foram rodados de novo.
  `WaitForSyncedWriters` sozinho não prova a versão de 4.2 para produtor enviado depois do último sync. Referência
  Fritchii: `DmaPusher::Step` espera/reconsulta também no caminho inicialmente não marcado, com limites experimentais
  declarados; não sustenta dispensar essa ordem por diagnóstico desligado.
  **Fecha quando:** fechar uma regra que cubra, antes de confiar no negativo, todo produtor anterior ao corte escolhido
  da entrada, desde a primeira página, em `copy` e em `drain`; definir publicação e observação do alvo. Não se pode
  admitir “uma leitura velha por página” nem condicionar o conserto à observação de um contador: `AGENTS.md` 4/4.1 não
  permite relaxar comandos. Delimitar também os produtores cobertos pelo filtro: os dois `gpu_modified_ranges.Add`
  não provam cobertura de toda escrita possível. Em particular, `SynchronizeAndMarkStorageBinding` passa `use.mark`
  (janela/alcance), não necessariamente todo `binding.size`; uma marca conservadora para comandos não pode herdar uma
  falsa ausência de escrita fora da janela. Decidir suporte/fallback para produtores fora do buffer cache, como 4.2
  já exigia. Casos dirigidos devem cobrir primeira escrita, produtor posterior ao sync e faixa fora da marca parcial.

- **[B] CL-B2 — uma cópia por página e contador só de GPU não definem a versão das palavras.** (Verificado em 15.2
  passos 3–5.) Exemplo: snapshot contém cabeçalho H0 e argumento A0; compute escreve apenas A1; CPU reutiliza o cabeçalho
  com H1 depois de uma conclusão antecipada. Copiar a página inteira pode fornecer cabeçalho antigo não sincronizado
  ou H1; drenar, descarregar A1 e fazer `UnsafeRead` fornece H1+A1. Nenhum é necessariamente H0+A1, a versão de 4.2.
  Drenar a trás resolve ordem, não reuso da CPU. O próprio modelo tem `cpu_reuse_no_hold`, negativo inclusive para
  `exact-drain`. Contador só das escritas GPU também não invalida cópia quando a CPU reescreve os bytes; em retomada
  ou após remapeamento, a identidade física da página não substitui a identidade da entrada.
  A referência preservada tem `copy_begin/end`, `synced_writes`, acompanhamento de host writes e `gpu_words`
  (`Nx2ReadListCopy`, `Nx2ReadListWords`, `Nx2NoteListHostWrite`); parte está condicionada a EXP40 e não constitui
  garantia universal. O rascunho não pode reduzir isso à igualdade de contador sem definir outra prova suficiente.
  **Fecha quando:** fechar a versão consumida (ou substituir explicitamente 4.2 com prova equivalente), a composição
  de faixas GPU com as demais palavras preservadas, a validade perante escrita CPU/remapeamento e o corte comum para
  entradas de várias páginas/retomadas. Definir quando a cópia e o fallback são admissíveis; nenhum byte fora da faixa
  válida do staging pode ser interpretado como comando. Reaproveitar os casos de escrita parcial, reuso CPU, dois
  produtores, remapeamento e retomada, com oráculo independente e mutações; só testar a tabela de decisão não basta.

- **[B] CL-B3 — posição, Pending e destruição ainda são lacunas de contrato.** (Verificado por leitura do código e
  15.2/15.6.) O `GpuSplit` local só fornece `Publish`, `Drain` e espera de espaço; não rastreia último escritor/sync.
  Seu `consumed` é publicado em blocos e `Stop` zera as posições inclusive na troca de precisão. O scheduler local
  (`control/scheduler.cpp`, `Push`/`ResumePending`) mantém e retoma apenas `HasPendingNativeAcquire`; retornar de
  `DmaPusher::Step` sem integrar outro motivo pendente não garante nova tentativa e pode deixar o canal esquecido.
  15.6 pergunta pelo fim da sessão/troca de split, mas o rascunho não decide quem conserva canal, entrada, posição e
  cópia enquanto se espera, nem o que acontece se a sessão termina. Essas escolhas não são lacunas locais do codador.
  **Fecha quando:** fechar os eventos que avançam o alvo (incluindo produtores por macro/draw/DMA e o corte de canal),
  publicação/acquire e progresso da espera de posição; definir estado pendente, dono e identidade de canal/entrada,
  gatilho de retomada, revisão de validade e erro/cancelamento. Espera não pode segurar mutex necessário ao produtor.
  Definir reset/época de posições e descarte de pedidos no stop/restart, mudança de split e fim da sessão, sem leitura
  de staging liberado. Casos dirigidos: alvo entre publicações de `consumed`, outro canal progride enquanto um espera,
  retomada sem submissão nova, troca de split e duas sessões no mesmo processo. Não exige escolher uma implementação
  particular de fila, mas exige o protocolo antes de codar.

- **[B] CL-B4 — tick concluído não basta para ler staging não coerente.** (Verificado no passo 5: tick livre → copia
  palavras, sem etapa de visibilidade CPU.) O contrato local de download exige barreira de transferência para leitura
  host, conclusão real e `InvalidateStaging` antes de acessar bytes não coerentes. `vk_rasterizer.cpp`, o `Env::Copy`
  de `CaptureCommandList`, já grava TRANSFER_WRITE→HOST_READ e seu `Env::Invalidate` usa o descritor imutável do ref;
  `vk_staging_buffer_pool.h`/`staging_invalidate.h` distinguem memória coerente, não coerente e descritor ausente.
  Um tick concluído não invalida o cache da CPU. Copiar esse trecho da referência sem o contrato local regrediria 7.7.
  **Fecha quando:** declarar o protocolo completo GPU-write→copy→host-read, submissão efetiva e conclusão da cópia,
  invalidação conforme o descritor e tratamento de falha antes de publicar bytes. Reaproveitar a receita existente;
  a frente não pode consultar/mutar pool ou scheduler não autorizado sob a promessa de “só a trava das cópias”.
  Lifetime exige GPU concluída e exclusão de leitor CPU antes de devolver o ref ao pool; isso vale para aposentadoria
  normal e shutdown. Ampliar os casos existentes de staging/invalidação e lifetime, com ramo não coerente e mutação
  que retire a invalidação, além do relógio de ticks substituto.

- **[D] CL-D1 — custo do negativo e das cópias precisa de medida própria.** O contador de entradas marcadas perto de
  zero no FE não mede espera por produtor antes da decisão negativa (CL-B1). Espera de posição pode custar tanto quanto
  um dreno quando o último escritor está no fim do ring; submissão por escrita e bits pegajosos podem amplificar cópias
  por falso positivo. Alternativa: medir alvos/posições esperados, bytes efetivamente copiados, submits e esperas também
  nas entradas não marcadas, com stats desligadas no caminho comum preservado. A/B `copy`/`drain`/`off` e saldo por jogo
  continuam devidos antes do `main`, incluindo o Bananza que motivou o item; uma captura a 29 FPS não é esse A/B.
- **[D] CL-D2 — atribuição das lascas ainda é hipótese.** A imagem e a bissecção de 14 sustentam a investigação, mas
  não demonstram que `RefreshParametersImpl` misturou quadros. Em 15.1/14.1 há frases que apresentam essa causa como
  estabelecida. Alternativa: manter o grau de hipótese e validar a primeira divergência; mesmo chão sem lascas em uma
  cena não prova exatidão universal do consumidor.
- **Fora do diff:** nenhum bloqueante independente novo de produto. CL-B1 a B4 são requisitos do desenho proposto,
  conferidos também contra contratos e consumidores existentes, não autorização para ampliar o escopo por conta própria.

**Procurado/reaproveitável (verificado):** `code-index.md` aponta para `GpuSplit`, `command-list-harness`, o modelo de
contratos e staging; 4.2/11 e `gpu-contract-harness` já têm os oráculos de versões/esperas, `CaptureCommandList` a
receita de cópia/visibilidade e o descritor de staging já é seguro para leitura sem acessar o pool. Os bits atômicos
novos têm motivo (publicação concorrente/pegajosa); `PageFilteredRangeSet` não é substituto concorrente pronto.
Os testes devem ampliar esses mecanismos; um harness novo só da decisão pura não verifica a integração do contrato.

**Referência e limite:** leitura da árvore Fritchii `4f5c531` guardada em `docs/reference/`, extraída só em scratch,
nos símbolos citados e em `WaitForWriters`/`WaitForSyncedWriters`/`WaitForSync`. A tentativa de ler `xDarkWindx/xLichx`
`87d84d5` via conector retornou 404; não havia ferramenta `add_repo` disponível. Não foi possível conferir essa ponta
do Lichii nesta sessão; isso limita a atribuição ao fork, não os contraexemplos locais nem é bloqueante por si só.

**Rodou:** só leitura de desenho, código local, referência preservada, testes/modelo e registros; `git diff --check`.
**Não rodou:** nenhum teste de implementação nova (é só desenho); modelo/harnesses antigos, mutações, MSVC, Vulkan,
GPU, jogos ou A/B não repetidos. Os contraexemplos acima são intercalações do protocolo e casos históricos do modelo,
não novas medições. Próximos ids: CL-B5/D3. Volta somente o delta dos bloqueantes e o que o fechamento novo tocar.

### 15.10 Parecer do delta de CL-B1 a CL-B4 sobre `e8db0b1` (revisor, 2026-11-14; caixa 35)

**Veredito:** bloqueado. [B] abertos nesta etapa: CL-B1 e CL-B2, correções incompletas. Nenhum [B] novo independente.
15.8 e seu complemento 15.9 foram lidos como um fechamento; não se reabre a etapa B do rascunho original.

**Recorte aceito:** implementar primeiro o consumidor síncrono é decisão de escopo válida. Sem canal pendente novo,
sem staging privado novo e usando o download existente, **CL-B3 e CL-B4 não se aplicam à etapa 1**. Isso não aprova os
protocolos retirados para a etapa 2. `DrainBack` completo permite o uso do rasterizador pela frente; o download real
usa `ReadDownload` (espera + invalidação). `Publish` seguido do laço de `WaitForBack`, com `consumed` adquirido,
serve para esperar um alvo processado; publicação em blocos só amplia a espera. Reset junto das posições em stop/start
é consistente com o recorte síncrono, sem pedido sobrevivendo à troca. Não exige importar a fila pendente da referência.

- **[B] CL-B1, incompleto — o corte não prova dependência satisfeita nem cobre a primeira lista fora da janela.**
  **Parte que melhora (verificado):** o passo 2 coloca uma espera antes do teste negativo; o bitmap inteiro do binding
  impede a falsa ausência que vinha de usar só `use.mark`. A existência de corte de host é uma hipótese de referência
  explicitamente declarada, o que melhora o grau da afirmação, mas não demonstra a exatidão da nova versão.
  **O que falta:** (a) 15.8 substitui a versão de 4.2 por “antes do último ponto de espera”, permitindo ignorar produtor
  enviado depois dele. Os casos históricos `no_dependency`/`producer_after_wait_new_page` deixam de ser requisitos
  satisfeitos e passam a ser resultados a relatar. É mudança de contrato, não conserto daqueles casos. Aceitar esse
  corte exige sustentar a premissa de visibilidade do hardware e definir a versão escolhida; zero diferenças num jogo
  não demonstra essa premissa. (b) O acquire de `FenceAction` local não espera a condição: `puller.cpp`,
  `ProcessFenceActionMethod`, tem `WaitFence` comentado e só manda `ReleaseFences` para a trás. Esperar o alvo desse
  callback não garante que o produtor de outro canal já foi enviado/satisfez o syncpoint. A etapa 1 precisa definir
  o comportamento desse acquire ou não usá-lo como prova de dependência satisfeita. (c) O próprio passo 5 ainda admite
  bytes de comando produzidos fora da janela na primeira lista; o aviso não recupera os bytes. A mitigação de dados
  de 7.9.22 não pode ser estendida a comandos sob o nome `exact` (`AGENTS.md` 4/4.1).
  **Outro efeito do complemento 15.9 (verificado):** memorizar a consulta das páginas por geração pode poupar a busca,
  mas não pode pular a marca de nova escrita em `gpu_modified_ranges`: um flush apaga a sujeira, sem mudar a geração
  das páginas de lista. Além disso, `DownloadBufferMemory` começa em `memory_tracker.ForEachDownloadRangeAndClear`;
  adicionar só uma interseção ao conjunto de intervalos não basta se o tracker não a considera suja para download.
  **Fecha quando:** fechar e justificar o corte/condição que autoriza o negativo, incluindo outro canal e o acquire
  de syncpoint; preservar comportamento definido nos casos sem dependência conforme o contrato escolhido, sem chamar
  hipótese de prova. Recuperar bytes fora da janela desde a primeira lista ou recusar/suspender explicitamente a
  execução cuja versão não se pode garantir, sem executar comando conhecido como incompleto. Garantir que cada nova
  escrita nas páginas candidatas chega aos dois mecanismos que habilitam o download; memoização pode eliminar busca,
  não esses efeitos. Casos dirigidos: primeira leitura fora da janela, nova escrita após flush com a mesma geração,
  produtor posterior ao corte, acquire ainda não satisfeito e produtor de outro canal.

- **[B] CL-B2, incompleto — sujeira atual não é proveniência das palavras da entrada.** (Verificado no passo 4a–c
  e em `BufferCache::DownloadBufferMemory`/`WriteMemory`/`OnCPUWrite`.) A composição resolve H0+A1 apenas enquanto A1
  continua nas faixas sujas e disponível no host. **Contraexemplo que a regra do desenho permite:** duas entradas já
  submetidas têm A0 na cópia, P escreve A1 antes do corte de ambas, sem reescrita intermediária. O primeiro positivo
  guarda a faixa, faz flush e compõe A1. O flush subtrai a faixa. O segundo continua positivo pelo bitmap pegajoso,
  mas 4a encontra conjunto vazio e 4c escolhe A0 do snapshot. Ambos deveriam consumir A1, inclusive pela nova versão
  de 15.8. Uma leitura anterior da CPU que descarregue a faixa produz a mesma perda de proveniência.
  **Reuso CPU ainda não resolvido:** quando `WriteMemory` retira uma faixa depois de reuso, escolher A0 da submissão
  não recupera A1 do produtor anterior ao corte. E a afirmação “uma escrita CPU já tira a faixa” não vale em geral:
  `OnCPUWrite` retorna `true` para escrita segurada sem chamar `WriteMemory`; `CachedWriteMemory` aplica esse aviso
  depois. Confundir notificação, gravação guest e upload omite a janela que o modelo existente já separa.
  **Retomada/remapeamento:** usar toda a memória atual sem snapshot e traduzir pelo mapeamento atual “como hoje”
  mantém os riscos anteriores; não os transforma em contrato exato. Não há identidade que ligue as palavras originais,
  o produtor e o mapeamento no novo passo 4.
  **Fecha quando:** fechar uma proveniência/validade que sobreviva a downloads e reuso e permita compor a versão
  definida para cada entrada, inclusive depois de flush anterior, retomada e mudança de mapeamento. O conjunto de
  sujeira pode continuar decidindo downloads, mas não pode ser o único registro de quais palavras substituem o snapshot.
  Se uma versão não estiver disponível, declarar um terminal seguro, sem executar palavras de época indefinida.
  Ampliar os testes existentes com dois fetches submetidos antes de P separados por flush, CPU-read que limpa a faixa,
  reuso com aviso segurado ainda não aplicado, remapeamento e retomada. O oráculo precisa preservar A1, sem ser uma
  réplica que derive o esperado do mesmo conjunto de sujeira.

**Sobre CL-D1/D2 e 15.9:** deixas incorporadas por decisão do planejador; não pedem rodada própria. A preocupação
com o custo do bitmap inteiro é pertinente: os contadores de `ApplyNativeStorageEffects` somam `binding_size`,
não bytes comprovadamente gravados pelo shader. Converter o volume em páginas/64 é uma estimativa da varredura ingênua,
não medição de custo da implementação ainda inexistente. O conjunto de faixas memorizadas e sua geração podem reduzir
esse custo; precisam conservar os efeitos de CL-B1 e declarar crescimento/limpeza. A atribuição das lascas continua
hipótese, como o fechamento corrigiu.

- **[D] CL-D3 — rastreabilidade e grau das medidas de 15.9.** A partida Bananza `131909`/`547225b` citada na tabela
  não está entre os logs/índice guardados nesta ponta; a pasta de Bananza nova contém a captura. Portanto os números
  dela foram lidos como relato do planejador, não medida reproduzida pelo revisor. Guardar a fonte usada na análise
  conforme `AGENTS.md` 2 ou apontar precisamente o artefato. Os 0,2% da diferença inclusiva/exclusiva de `Step` também
  não demonstram que uma tradução e uma leitura atômica nova “cabem nisso”; tratar essa frase como estimativa até A/B.
- **Limite do aceite diagnóstico:** `EDEN_LIST_DIAG=cmd` publica `AMG-not-proven`, `limited-dependency` e cobertura
  limitada de produtores (`dma_pusher.cpp`, `cmd.h`). Zero diferenças só é útil com entradas efetivamente comparáveis,
  sem indisponibilidade/timeout/época inválida e com o mesmo corte. Não prova cobertura dos negativos nem de produtores
  excluídos pelo passo 6; não fecha CL-B1/B2. Produtor realmente independente e fora da entrega pode continuar como
  risco preexistente, mas não pode ser usado para justificar ler dado velho num caminho vendido como exato.
- **Fora do delta:** nenhum novo bloqueante de produto. Os pontos acima são os requisitos de CL-B1/B2 e consequências
  dos novos mecanismos de corte/composição/memoização, não pedido de implementar a etapa 2 agora.

**Rodou:** só leitura de 15.8/15.9, dos símbolos locais citados, dos contratos/modelos existentes e dos índices de logs;
`git diff --check` limpo. **Não rodou:** testes/modelo antigos, mutações, MSVC, GPU, jogo ou A/B: não há implementação
nova a testar; os contraexemplos são intercalações deduzidas do protocolo. O acesso ao xLichx mantém o limite de 15.7
(404 anterior; `add_repo` não disponível nesta sessão); não foi repetida a tentativa nem atribuída confirmação nova
à ponta da referência. Próximos ids permanecem CL-B5/D4. Volta só o delta de CL-B1/B2 e o que ele tocar.

### 15.11 Divergência levada ao usuário (planejador, 2026-11-14; sobre `49e0cd1`)

CL-B1 e CL-B2 seguem abertos depois do delta (15.10). Pela regra de `AGENTS.md` 2 ("Limite, para divergência"), não há
terceira rodada entre os papéis: o usuário decide. **O usuário pediu uma terceira opinião antes de decidir.**

**Aceito pelo planejador, sem divergência (vai no próximo fechamento, seja qual for a decisão):** CL-B1(b), o acquire de
`FenceAction` não espera aqui (`puller.cpp`, `ProcessFenceActionMethod`, `WaitFence` comentado) e não serve de corte;
CL-B1(c), a janela de 7.9.22 não pode valer para comandos na primeira leitura; a memoização de 15.9 não pode pular a
marca de escrita nova depois de um flush; o contraexemplo de CL-B2 (dois positivos sobre a mesma faixa separados por um
flush: o segundo compõe A0) é defeito real da composição de 15.8 passo 4c.

**A divergência: qual é a versão "exata" das palavras de uma entrada em página escrita pela GPU.**
- **Revisor (versão de 4.2):** as palavras da submissão, com as faixas que todo produtor anterior à entrada escreveu.
  Pede um registro de proveniência que sobreviva a downloads, reuso pela CPU, remapeamento e retomada (não existe; desenho
  grande), e não aceita o corte no último ponto de espera do host sem prova da premissa de hardware.
- **Planejador (versão da referência, Lichii e Fritchii):** as palavras da memória no momento da leitura, depois de a GPU
  terminar o trabalho anterior ao último ponto de espera do host (acquire de semáforo e nativo, entrada `sync`;
  `FenceAction` só se passar a esperar). É o que a GPU do console busca. Sem composição com a submissão, o contraexemplo
  de CL-B2 deixa de existir (a segunda entrada lê a memória, que tem A1). Risco que sobra: a CPU do jogo reescrever a
  lista depois do produtor e antes da leitura, que também é corrida no console. Grau: hipótese da referência para a
  premissa de hardware; a referência desenha o chão certo em Fast (14.1).
- **Restrição das regras:** `AGENTS.md` 4.1 não deixa mitigação relaxar comandos. A versão da referência só pode entrar
  se o usuário a definir como a versão exata deste caso; o planejador não pode declará-la como mitigação.

### 15.14 Parecer do delta de CL-B1/B2 dentro da decisão do usuário (revisor, 2026-11-14; sobre `1c5147f`)

**Veredito:** bloqueado. [B] abertos nesta peça: CL-B1 (somente o limite adicional do passo 6(i)) e CL-B2
(inicialização incompleta da proveniência). Nenhum [B] novo independente. Caixa 36; fechamento 15.13, decisão 15.12.

**Decisão respeitada, sem reabrir a divergência:** o corte é o último ponto de espera do host definido em 15.12; a base
é a cópia da submissão, sobreposta pela proveniência GPU. Produtor posterior ao corte pode ou não entrar. Não exijo a
versão antiga de 4.2 nem que `no_dependency`/`producer_after_wait_new_page` tenham o resultado antigo. Reuso CPU sobre
palavra GPU, remapeamento e retomada são limites aceitos pelo usuário, com contador; não bloqueiam por si a etapa 1.
O grau da fonte sobre o hardware continua o registrado na decisão, sem pretensão de verificação nova do manual.

**Partes atendidas (verificado por leitura):**
- **CL-B1, corte:** `FenceAction::Acquire` foi removido, coerente com `ProcessFenceActionMethod` local, que só agenda
  `ReleaseFences` e não satisfaz a condição. O alvo da entrada `sync`, `Publish`/espera antes do negativo e reset junto
  das posições atendem ao recorte decidido. Acquires já satisfeitos usam o dreno existente; não se exige protocolo
  novo de canal pendente nesta etapa. A fronteira de produtores de outro canal fica como 15.12 decidiu.
- **CL-B1, efeitos por escrita:** a memoização ficou restrita aos bits pegajosos; os passos 3/4 executam novamente os
  efeitos de nova escrita, incluindo intervalo sujo e `memory_tracker.MarkRegionAsGpuModified`. Isso atende ao
  requisito que `DownloadBufferMemory` efetivamente usa (`ForEachDownloadRangeAndClear` + interseções sujas), e ao
  caso de escrita nova após flush sem mudança da geração de páginas de lista. O conjunto ordenado reduz a varredura.
- **CL-B2, depois de conhecida a página:** o registro separado sobrevive ao flush e deixa os dois positivos A1/A1
  corretos quando a faixa foi incorporada antes do primeiro download. O nome `cut`, sem `exact`, e os contadores de
  reuso aplicado/segurado seguem a decisão. A trava do cache é necessária também ao consultar proveniência nos avisos
  de CPU: o `OnCPUWrite` existente pode retornar antes de aplicar o aviso, e o desenho agora o inclui explicitamente.
- **CL-B3/B4:** continuam fora da etapa 1 síncrona; o download existente usa `ReadDownload`, sem staging privado novo.

**O que ainda falta dentro do contrato decidido:**

- **[B] CL-B2 — proveniência perdida antes de a página virar lista.** O passo 4 só começa a registrar uma página
  quando ela já é conhecida como lista; na primeira leitura positiva recupera apenas o que ainda estiver em
  `gpu_modified_ranges` e intersectar aquela entrada. **Contraexemplo permitido por 15.13:** uma entrada já submetida
  guarda A0; P escreve A1, antes do corte aceito; uma leitura da CPU faz download de A1 antes do primeiro fetch da lista;
  `DownloadBufferMemory` remove a faixa suja. O bitmap continua positivo, mas a página ainda não tinha proveniência:
  na primeira composição o conjunto recuperado é vazio, portanto sai A0. Não houve reescrita CPU, remapeamento ou
  retomada: nenhum dos três limites de 15.12 cobre esse caso. A memória já tem A1, mas o consumidor não sabe quais
  palavras devem substituir o snapshot. O teste de “leitura da CPU que limpa a faixa” exigido pelo próprio fechamento
  precisa começar **antes** da inscrição da página, não só depois dela.
  Há uma lacuna relacionada: o primeiro fetch incorpora apenas faixas que cortam a entrada; uma escrita anterior em
  outra região da mesma página não entra automaticamente na proveniência só porque a página passou a ser conhecida.
  O passo 5(a) lê sujeira, mas 5(c) sobrepõe somente a proveniência; é preciso fechar como essa faixa é incorporada.
  **Evidência (verificado):** `BufferCache::DownloadBufferMemory`, `gpu_modified_ranges.Subtract` após selecionar as
  cópias; 15.13 passos 3, 4 e 5(a–c). É o mesmo requisito de proveniência persistente de CL-B2, não retorno à versão de 4.2.
  **Fecha quando:** garantir que a proveniência necessária a uma entrada não é perdida por download anterior à sua
  primeira classificação, e definir a incorporação de todas as faixas relevantes anteriores à inscrição da página.
  A solução pode antecipar o registro ou preservar informação suficiente por outra forma; não imponho um ledger
  global. Casos dirigidos: A0 submetido/P→A1/CPU-read→download/corte/fetch deve consumir A1; e duas regiões da mesma
  página escritas antes da inscrição, consumidas por entradas diferentes. Oráculo independente e mutação que perca
  esse histórico. O caso já resolvido (página conhecida antes do flush) permanece como controle.

- **[B] CL-B1 — 6(i) acrescenta um limite não enumerado em 15.12.** O passo admite que a primeira lista use snapshot
  sem bytes GPU fora da janela de storage, prosseguindo com aviso. A decisão 15.12 autoriza reuso CPU sobre palavra
  GPU, remapeamento e retomada; não enumera primeira leitura fora da janela. Esse ponto já estava aceito sem
  divergência como reparo necessário em 15.11, e continua independente da escolha do corte/base. Os bits largos do
  passo 2 fazem a entrada ser positiva, mas não recuperam dados nunca marcados para download. Registrar a página
  depois não corrige a primeira execução. Renomear a política também não amplia a decisão do usuário.
  **Fecha quando:** cobrir essa primeira leitura dentro do contrato escolhido, sem executar palavras incompletas;
  ou registrar uma decisão explícita do usuário que inclua esse **quarto limite**, com o contador, o alcance e o que
  o retoma. Isso não pede nova discussão sobre o corte ou a base. O teste de primeira leitura fora da janela deve
  conferir o comportamento escolhido, além de observar um contador. A referência a produtores externos ao cache
  continua como risco preexistente declarado; não foi usada aqui como bloqueante novo nem como razão para reabrir 15.12.

**Limites do parecer:** não transformo os contadores aceitos pelo usuário em exigência de preservar versões nos três
casos dispensados; o futuro diff apenas terá de demonstrar que esses contadores existem e não afirmam garantia que
não foi implementada. As medidas/estimativas e a pendência de fonte de CL-D3 continuam como em 15.10; nenhum achado
novo de desempenho foi criado. Os testes listados são critérios para a execução futura, não resultados medidos.

**Rodou:** só leitura de 15.11–15.13, da decisão, de `OnCPUWrite`, `DownloadBufferMemory`, efeitos de storage e pontos
locais de espera/publicação; `git diff --check` limpo. **Não rodou:** modelos/harnesses antigos, mutações, MSVC, GPU,
jogo ou A/B: não há código novo e a decisão de versão não foi sondada de novo. Os contraexemplos são deduções do
protocolo, não medições de jogo. Próximos ids continuam CL-B5/D4. Volta só o delta desses requisitos restantes.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.16 Parecer do delta final de CL-B1/B2 sobre `c70f8c2` (revisor, 2026-11-14; caixa 37)

**Veredito:** aprovado, **desenho da etapa 1**. [B] abertos nesta peça: nenhum. CL-B1 e CL-B2 fechados no recorte
15.13 + 15.15. Não é aprovação de código nem da etapa 2; implementação e validação continuam devidas.

- **CL-B1 (decisão do usuário):** 15.15 registra explicitamente a aceitação do quarto limite, com o caso, o efeito
  na primeira entrada, contador/log por página, modo exato da janela como contorno e condição que o retoma. A
  divergência de escopo apontada em 15.14 está resolvida. Não reabro o corte/base de 15.12 nem exijo suspender essa
  primeira entrada contra a decisão. A política continua `cut`, sem afirmar exatidão nos quatro limites declarados.
- **CL-B2 (verificado no desenho):** o registro `gpu_written_words` começa em toda escrita registrada pelo cache,
  antes de qualquer inscrição como página de lista. Download e escrita CPU não o apagam; reset é por sessão.
  Portanto, no caso A0 submetido/P→A1/CPU-read→download/corte/fetch, o flush anterior pode limpar sujeira, mas não
  retira a faixa usada na composição: os bytes já baixados A1 substituem A0. A outra região escrita antes de a página
  ser reconhecida também permanece representada. Isso resolve os dois contraexemplos de inicialização de 15.14.
- **Separação de efeitos (verificado):** a memoização nova só poupa o `Add` idempotente da proveniência/bits. Não
  altera a obrigação de cada nova escrita em página de lista alimentar novamente o conjunto de sujeira e o tracker
  para download, já aceita em 15.13. Não confundir “faixa já conhecida como escrita” com “conteúdo atual já baixado”.
  O caminho de download local (`DownloadBufferMemory`/`ReadDownload`) continua responsável pela conclusão e visibilidade
  CPU; não se introduz staging privado nem canal pendente nesta etapa.
- **Testes futuros:** os dois casos de bootstrap, o controle com página conhecida antes do flush e as duas mutações
  propostas distinguem proveniência persistente de sujeira. O oráculo deve conservar A1 independentemente de ambos
  os conjuntos. O teste do quarto limite confere palavras, contador e log, como a decisão pede. Esses testes ainda
  não rodaram, pois não há implementação neste delta; serão conferidos na revisão do diff.
- **[D] CL-D4 — alcance do contador de reuso.** 15.15 mantém a contagem apenas em páginas já conhecidas como listas,
  enquanto a proveniência passa a existir globalmente. Uma CPU write anterior à primeira inscrição pode não ser
  contada; zero nesse contador não prova ausência de reuso na primeira composição. É limite da detecção, não nova
  oposição ao reuso aceito pelo usuário. Alternativa: explicitar esse alcance no contador/log e, se necessário à
  investigação, guardar evidência suficiente para a primeira classificação. Não ampliar o aceite a “nenhum reuso”.
- **Custo e arquitetura:** o novo conjunto usa a estrutura de intervalos já disponível (`Common::RangeSet` fornece
  Add/Clear/Intersects/ForEachInRange); não precisa de implementação paralela de intervalos. Crescimento até as faixas
  tocadas na sessão e memoização estão declarados, com contadores. São custos por escrita e por interseção, ainda sem
  medida; as rodadas de 15.9/15.13 continuam devidas, inclusive no Bananza. CL-D3 mantém seu encaminhamento anterior.
- **Fora do delta:** nenhum achado crítico novo. Escritas CPU posteriores à submissão sobre região de proveniência,
  remapeamento e retomada permanecem os limites aceitos, sem serem promovidos a garantias pelo registro pegajoso.

**Rodou:** só leitura do delta 15.15 contra 15.12–15.14 e dos contratos locais de intervalo/download; `git diff --check`
limpo. **Não rodou:** modelo/harnesses, mutações, MSVC, GPU, jogo ou A/B: só desenho mudou e não há suspeita de execução
anterior a repetir. Nenhum código ou dado real alterado pelo revisor. Próximos ids: CL-B5/D5. Só [B] de delta ou novo
mecanismo/contrato volta antes de codar; deixas são decididas pelo planejador e conferidas no diff.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.19 Leitura da entrega pelo planejador (2026-11-14; sobre `daa2fdd`)

Leitura superficial (`AGENTS.md` 2): relato, diff de `dma_pusher.cpp`, `gpu_split.*`, `buffer_cache.h` e `vk_rasterizer.cpp`.
Contagens não repetidas. Decisões sobre o que o relato deixou ao planejador:

- **Inscrição das páginas de lista pela frente, aceita.** `DmaPusher::ProcessGpuWrittenEntry` chama `GpuSplit::Drain`
  antes de `RasterizerVulkan::ReadGpuWrittenList`, que inscreve sob a trava do cache de buffers e só depois baixa e
  compõe (verificado no diff). Com a trás parada é o mesmo ponto do anel do `Defer`, dentro da exceção de `AGENTS.md` 4;
  o "Pare se" de 15.13 (a página entrar antes da composição) é cumprido. O que a derrubaria: um caminho que inscreva sem o
  `Drain` completo antes.
- **Corte valendo para a própria entrada com `sync`, aceito.** 15.13 passo 1 dizia "a próxima entrada"; esperar já
  nessa entrada é mais estrito, só custa a espera dela, e segue a referência citada no relato (Lichii, `NoteSync` antes da
  decisão; hipótese quanto ao hardware). Entra na medida do aceite (sítio `DrainListCut`).
- **Para o revisor olhar (não decidido aqui):** sem Vulkan, `RasterizerInterface::ReadGpuWrittenList` devolve
  `nullopt` e a entrada segue pela cópia sem log nem contador, com a política dizendo `cut` (falha silenciosa, `AGENTS.md` 5.1?); e se
  `WaitListCut` antes de toda entrada pode esperar a trás num ponto em que ela depende da frente.
- **Preexistentes, fora do item:** `command-list-harness` não compila desde `84c9e69c` e um caso do
  `back-stats-harness` falha na base `2c04ac5` (relato 15.18). Ficam como estão até a revisão do diff; o planejador abre
  item se o revisor confirmar.

### 15.20 Regressão relatada no Windows (usuário, 2026-11-14; registrada pelo planejador)

**Relato do usuário, sem log ainda:** com o build depois da etapa 1, o FE não passa de 7 FPS (era ~18 na praça em
`73a8ed95`, `draw-path-plan.md` 7.3) e o Ocarina tem várias pedras que viraram "lava" brilhante.
**Suspeito (verificado):** entre `73a8ed95` e a ponta, o único código em `src/` são os 7 commits da etapa 1, com o
padrão `cut`. **Hipótese do planejador (a conferir com os logs):** o bit pegajoso e a proveniência são marcados pelo
alcance inteiro do binding de storage (`MarkWrittenBuffer` com `binding.size`), não pelo que a GPU escreveu. Se um
ring de pushbuffer cai dentro desse alcance, (1) toda entrada vira positiva e drena a trás (FE a 7 FPS) e (2) a
composição troca bytes da cópia da submissão pelos da memória atual, que a CPU já reescreveu (comandos de outro
quadro: imagem errada). O que a derrubaria: `positive` baixo na linha `GPU-written command lists (15.13)`.
**Primeiro passo, sem recompilar:** FE na praça e Ocarina parado na sacada com `EDEN_POLICY=gpu_written_lists=off`, mais
uma partida de cada sem a variável, perfil `base` (o nível 1 já imprime a linha do item). Se `off` resolve,
o padrão volta a `off` (mecânico, do planejador) até a correção, e o defeito entra no parecer 39 como [B].


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.21 Parecer do diff sobre `1ca0dfb` (revisor, 2026-11-14; caixa 39)

**Veredito:** bloqueado. [B] abertos: **CL-B5, CL-B6 e CL-B7**. O desenho aprovado em 15.16 (no registro) não
constitui aceite da implementação. Esta seção ocupa 15.21 porque o planejador publicou o relato do usuário em 15.20
durante a revisão; a caixa ainda pede o rótulo 15.20.

- **[B] CL-B5 — regressões em jogos de referência com o novo padrão.** Evidência do usuário nesta sessão: FE não
  passa de 7 FPS e o Zelda/Ocarina tem pedras brilhantes; ao testar `EDEN_POLICY=gpu_written_lists=off`, respondeu
  “resolveu”. É uma comparação relatada pelo usuário, sem log, SHA do executável, FPS do braço `off` ou repetição;
  não é uma medida formal do saldo. Junto de 15.20, basta para bloquear o aceite do padrão novo; não se trata mais
  de risco apenas deduzido. `off` desliga espera, registro e composição: isola o conjunto, não qual dessas partes é
  a causa. Pontos de investigação: `DmaPusher::Step`/`WaitListCut`, `ProcessGpuWrittenEntry` e
  `BufferCache::NoteGpuWrite`. Fecha quando: o padrão entregue preserva velocidade e imagem nesses dois jogos, com
  build identificado e comparação nas mesmas cenas; se o planejador aplicar o retorno provisório a `off` de 15.20,
  o consumidor em `cut` continua aberto e precisa de correção e novo aceite, incluindo o chão do Bananza. Não se
  fecha o defeito apenas porque a chave permite evitá-lo; nenhuma exceção por título.

- **[B] CL-B6 — marcar páginas de lista além da janela sem atualizar antes os bytes da CPU permite executar comandos
  antigos, mesmo fora dos quatro limites aceitos.** Verificado no código sobre `1ca0dfb`:
  `buffer_cache.h:2313–2331` mantém `PlanNativeStorageUse`/`FarSyncRecord` (upload além da janela só na primeira
  utilização do quadro); `gpu_written_registry.h:84–86` aplica a interseção inteira com páginas de lista como sujeira
  e proveniência; `buffer_cache.h:2018–2022` marca o tracker; `ReadGpuWrittenList` baixa e compõe essa faixa.
  Contraexemplo reproduzido com os helpers reais e memória/driver substitutos:
  1. Binding gravável de 16 MiB, janelas de 8 MiB, página de lista em +9 MiB. A primeira utilização no quadro envia
     A0 ao buffer da GPU; a primeira leitura da página a inscreve como lista. O shader escreve apenas na janela.
  2. A CPU escreve A1 nessa página **antes da próxima submissão**; a cópia submetida contém A1. Não houve escrita
     real da GPU ali; o contador de reuso ainda não encontra proveniência nessa página.
  3. No mesmo quadro, o mesmo binding recebe `sync_rest_size=0`. A página conhecida passa a ser marcada para download
     e como proveniência, embora o shader continue sem escrever nela. O buffer ainda contém A0.
  4. Após o corte, o positivo baixa A0 sobre A1 e a composição substitui a cópia correta A1 por A0. A segunda leitura
     tem `past_window_pages=0`. Não há remapeamento, retomada, reuso CPU posterior à submissão nem primeira leitura.
  Sondagem `-O2`: **A0=160 consumido, A1=161 esperado**; controles com upload atualizado antes da marca e com `off`
  consumiram 161. `PlanNativeStorageUse`, `FarSyncRecord` e seu resultado foram extraídos sem alteração usando o
  `block` de `tools/storage-cache-harness/extract.py`; registro, composição e `Common::RangeSet` são os cabeçalhos
  reais. Memória, tracker e driver foram representados por um byte e pelo efeito da callback: não foi execução do
  cache completo nem do jogo. É um defeito verificado dessa sequência, **hipótese** quanto à causa das pedras.
  Fecha quando: o caminho não pode promover uma cópia antiga do host a palavras de comando sobre bytes CPU novos
  anteriores à submissão; acrescentar o caso combinado ao harness existente, com controle que falha sem a correção,
  mantendo o teste de escrita real da GPU além da janela e os limites de custo. Só ampliar a marca de download não
  cumpre essa condição. A solução pertence ao contrato de memória, não a uma condição por jogo.

- **[B] CL-B7 — backend sem consumidor cai silenciosamente na fonte antiga.**
  `RasterizerInterface::ReadGpuWrittenList` (`rasterizer_interface.h:230`) retorna `nullopt` por padrão; apenas o Vulkan
  o implementa. `ProcessGpuWrittenEntry` (`dma_pusher.cpp:404–406`) devolve `false` antes dos contadores, e `Step`
  (`:309–315`) executa a fonte antiga. Em Fast no OpenGL, os produtores do cache comum podem marcar os bits e chegar
  aqui; o anúncio da política continua `cut`. Viola `AGENTS.md` 5.1. Fecha quando: indisponibilidade/fallback e seu
  alcance são observáveis, sem anunciar o consumidor como aplicado; um caso com backend que retorna `nullopt`
  distingue esse resultado de uma composição bem-sucedida. Não exige implementar o consumidor no OpenGL.

- **[D] CL-D5 — indicadores do registro sobrevivem à partida.** `BackStats::BeginSession` não zera
  `shared.gpu_lists.known_pages`/`word_intervals`; `Report` só os lê, inclusive no esvaziamento inicial
  (`back_thread_stats.cpp:818–828`). Só uma nova página/adição atualiza os valores em `buffer_cache.h:2030–2045`.
  A segunda partida pode anunciar páginas e intervalos da primeira até ter atividade própria. Os avisos usam
  contadores `static` de processo também. Alternativa: zerar os indicadores na abertura da sessão e reaproveitar
  `Common::LogBudget` para os limites por partida; ampliar o caso de duas sessões do `back-stats-harness`.

**Pontos específicos pedidos, por leitura:** a inscrição pela frente vem depois de `Drain` completo e sob
`buffer_cache.mutex`; `NoteWrite` roda sob a mesma trava nos produtores, e `OnCPUWrite` a obtém no rasterizador. Os
bits são atômicos, zerados antes de criar a GPU; o acquire de `consumed` ordena as marcas anteriores ao corte. A
memoização não pula a callback que suja novamente páginas de lista. Precisão sobre a hipótese de 15.20: os bits usam
`binding.size`; a proveniência começa em `use.mark` e se amplia nas páginas de lista, não em todo o binding de saída.
Não achei ciclo novo de dependência frente/trás:
`WaitListCut` não retém trava de cache e espera execução do anel, sem exigir trabalho futuro da frente; as dependências
de guest continuam no puller. Isso não demonstra custo aceitável: CL-B5 exige a medida. Os 11 casos informativos de
`cut` são os produtores sem corte host descritos em 15.12; as variantes com `sync` continuam exigidas. O modelo não
executa o DmaPusher/cache real e não cobre CL-B6; seus verdes não afastam as regressões observadas.

**Fora do diff:** os dois problemas de harness de 15.18 continuam limitações, sem nova atribuição causal: a falta de
`FrontState::loop` está nos fakes do `command-list-harness`; a falha do back-stats na base foi relatada pelo codador,
não reproduzida aqui. Nenhum aceite é ampliado por esses resultados parciais.

**Rodou:** uma sondagem nova `-O2`, 1 sequência de CL-B6 e 2 controles, após a suspeita de interação entre as janelas e
a marca inteira de páginas; leitura do diff, fechamento, relato e contagens; `git diff --check`, `docs-check` e
`code-index --check`. Busca reaproveitada: `findings.md`, `code-index.md`, casos de `storage-cache-harness` e dos três
cabeçalhos de `gpu-written-lists-harness`, mais o extrator existente. **Não rodou:** harnesses/mutações/sanitizers já
relatados em 15.18 (não repetidos); MSVC, Vulkan real, GPU, jogos ou A/B local (a nuvem não roda os jogos). Nenhum código
de produção/teste ou dado real alterado pelo revisor. Próximos ids: CL-B8/D6.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.23 Desenho do delta da etapa 1: marcar o que o cache sabe, não o alcance (planejador, 2026-11-14; rascunho para o revisor; sobre `0b1967f`)

**Classe:** contrato (muda 15.13 passos 2 e 3 e 15.15 passo 1: o que entra nos bits e na proveniência). Responde
CL-B5 (com nova medida), CL-B6, CL-B7 e CL-D5.

**Causa no FE (verificado no log `194539` e no código; o efeito do jogo é hipótese forte).** As páginas de lista do FE
não são escritas pela GPU: (a) a soma do contador "first read past a storage window" ao longo da partida (~240/s em
relatórios de 4 s, ~970 páginas) bate com as ~1.000 páginas de lista, então quase todas ganharam o bit só pelo
**alcance inteiro** de um binding de storage escrito, fora do que o cache marca; (b) as páginas formam blocos de
1 MiB e de 256 KiB (`0x20e21000`, `0x20f21000`, …; `0x24121000`, `0x24161000`, …) e a CPU escreve palavras de 4 bytes
nelas 0,4 s depois da primeira leitura (`0x21721008`, `0x21521238`): é o ring de comandos que a CPU monta. O FE liga
bindings nativos que cobrem dado da CPU (o motivo do PR #816 do Lichii, `gpu-contract-inventory.md` 7.9.20). O passo 2
de 15.13 ("a faixa inteira do binding") pôs esse ring nos bits; daí toda entrada drena (CL-B5) e a aplicação "sempre, a
faixa inteira" nas páginas de lista suja e compõe bytes que a GPU não escreveu (CL-B6).

**A referência (verificado em `docs/reference/fritchii-v5.8.4-4f5c531`, `buffer_cache.h`, `MarkWrittenBuffer` e
`Nx2NoteListWrite`; `nx2.h`, `Nx2MarkGpuWritten`):** os bits recebem só a marca (`mark`: o alcance provado ou o teto de
8 MiB), a mesma faixa que entra em `gpu_modified_ranges`; nas páginas de lista, a escrita marca as palavras da faixa
marcada e só estende ao fim da página quando o teto cortou a marca. A referência desenha o chão do Bananza em Fast assim.

**Mecanismo:**
1. **Bits e proveniência = o que o cache registra como escrito pela GPU** (os dois `gpu_modified_ranges.Add`: a marca
   do binding, que é o alcance provado ou a janela de 7.9.22, e a `DMACopy`). Saem: o alcance inteiro em
   `MarkWrittenBuffer` (`whole_size`), o conjunto `past_window` e a aplicação "sempre, a faixa inteira" nas páginas de
   lista (`GpuWrittenRegistry::NoteWrite`, o `apply`). A página de lista continua existindo só para o contador de reuso
   da CPU e para os indicadores.
2. **A escrita da CPU tira a proveniência** dos bytes que escreve (`OnCPUWrite`, aplicada ou segurada, e
   `CachedWriteMemory`): o último escritor desses bytes é a CPU, e a cópia da submissão já os tem quando ela escreveu
   antes da submissão. Substitui o "a escrita da CPU também não" de 15.13 passo 4 e 15.15 passo 1; o download por
   leitura da CPU continua sem apagá-la (CL-B2 segue resolvido). Depois de um `Subtract`, a memoização da proveniência é
   esvaziada (uma escrita da GPU seguinte na mesma faixa tem de entrar de novo). O contador de reuso continua contando
   essas escritas sobre páginas de lista, antes do `Subtract`.
3. **Bytes escritos pela GPU além da janela** passam a ser, para o consumidor, o que já são para o resto do emulador
   (7.9.22: não chegam à memória do jogo, à CPU nem ao cache de texturas): a entrada usa a cópia da submissão neles,
   sempre, não só na primeira leitura. É a exceção de 4.1 que o usuário já decidiu (janela de 8 MiB, 7.9.22), agora
   valendo também aqui; substitui o "quarto limite" de 15.15, que era só a primeira leitura. Exato continua
   selecionável: `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` (o binding inteiro vira marca, de verdade, para todos). Linha e
   texto da política dizem isso; o contador "first read past a storage window" sai.
4. **CL-B7:** o rasterizador diz se tem o consumidor (`SupportsGpuWrittenLists`, falso por padrão, verdadeiro no
   Vulkan). Sem ele, `cut` pedido vira `off` efetivo na sessão, com uma linha `[GpuWrittenLists]` de nível aviso
   ("requested cut, the renderer has no consumer: off") e sem espera de corte nem registro. `ReadGpuWrittenList`
   devolvendo `nullopt` com suporte declarado vira erro contado e logado (uma linha por sessão), nunca silêncio.
5. **CL-D5:** indicadores (`known_pages`, `word_intervals`) zerados no começo da sessão, e os limites de linhas de log
   por sessão com `Common::LogBudget`, como o parecer sugere.

**O que não muda:** o corte (passo 1 de 15.13), o dreno da entrada positiva e a composição (passo 5), a política
(nome e modos), o filtro do Fritchii fora (15.13 passo 9), a releitura de macro, o padrão `off` até o aceite.

**Testes** (ampliar `gpu-written-lists-harness`, não criar outro): (a) binding com alcance maior que a marca: bits e
proveniência só na marca; página só no alcance nunca é positiva (mutação: marcar o alcance derruba); (b) a sequência de
CL-B6 do revisor (A0 no host, A1 da CPU antes da submissão, sem escrita real da GPU): consome A1, com o controle do
parecer; (c) CPU escreve sobre proveniência e a composição usa a cópia; depois a GPU escreve de novo a mesma faixa e a
composição usa a GPU (mutação: não esvaziar a memoização derruba); (d) leitura da CPU com download continua não apagando
a proveniência (o caso de CL-B2, mantido); (e) backend sem consumidor: `off` efetivo, linha e contador; com suporte e
`nullopt`: erro contado; (f) duas sessões: indicadores e limites de log zerados (`back-stats-harness`). Os casos de
"primeira leitura além da janela" mudam de expectativa (item 3) e o relato diz quais. `gpu-contract-harness`: sem
mudança de regra.

**Medida e aceite (Windows, com `EDEN_POLICY=gpu_written_lists=cut`, `base`):** FE na praça com entradas positivas
perto de zero e FPS dentro do orçamento contra uma partida `off` do mesmo build; Ocarina parado na sacada sem as pedras
brilhantes, com o número de positivas e o tempo da frente nelas (era ~310/s e ~40 ms/s: se continuar acima de 5% do
quadro, o filtro do Fritchii entra, 15.13 passo 9); Bananza no túnel em Fast com o chão. Só com os três o padrão volta
a `cut`.

**Pare se:** o Bananza só desenhar o chão com bytes além da janela (aí a saída é o alcance provado cobrir o produtor do
chão, não voltar ao alcance inteiro); houver outro caminho em que a CPU escreve bytes que o cache de buffers vê além de
`OnCPUWrite` e `CachedWriteMemory`.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.24 Parecer do desenho de delta sobre `cdcaa082` (revisor, 2026-11-14; caixa 40)

**Veredito:** bloqueado. [B] deste desenho: **CL-B6 (resto) e CL-B8 (novo)**. CL-B5 segue como gate de jogo;
CL-B7 e CL-D5 têm encaminhamento adequado no desenho, ainda não são correções implementadas.

- **[B] CL-B6 — limitar a marca não fecha o caso quando a marca supera a faixa sincronizada a cada uso.** O passo 1
  retira a ampliação pelas páginas de lista, mas o passo 3 oferece `MARK_WINDOW_MIB=0` sozinho como exato, sem mudar a
  sincronização. `NativeStorageBindingAt` (`buffer_cache.h`, campos `mark_size` e `sync_size`) calcula os dois lados
  independentemente; uma extensão provada também pode produzir marca maior que a janela de upload. Portanto esse
  caso continua alcançável, inclusive com a janela padrão e alcance provado, sem a callback que o delta remove.
  Contraexemplo do desenho, no mesmo quadro:
  1. Binding de 16 MiB, marca de 16 MiB, sincronização por uso de 8 MiB; comando em +9 MiB. A primeira utilização envia
     A0 ao host. Uma leitura positiva anterior baixa esse comando e deixa sua sujeira limpa.
  2. A CPU escreve A1 **antes da nova submissão**; `OnCPUWrite` vê a região limpa, marca CPU-dirty e, conforme o passo 2,
     subtrai a proveniência. A cópia submetida contém A1.
  3. `FarSyncRecord` já cobriu a faixa neste quadro, portanto `sync_rest_size=0`. A próxima utilização não envia A1,
     mas registra de novo os 16 MiB como gravados, inclusive o comando em que o shader não escreveu.
  4. O download dessa marca entrega A0, e a composição substitui A1 por A0. A remoção de proveniência da CPU não impede
     a marca posterior de reintroduzi-la. Não é reuso CPU posterior à submissão nem primeira leitura.
  **Sondagem nova:** 1 sequência com `PlanNativeStorageUse`/`FarSyncRecord` extraídos sem mudança, `RangeSet` e `Compose`
  reais; o `Subtract` proposto é modelado diretamente no `RangeSet`, e memória/driver/tracker são substitutos de um
  byte. Marca16/sync8 consumiu **160, esperado 161**; controles marca16/sync16 e marca8/sync8 consumiram 161. Não é uma
  execução do delta, que ainda não existe, nem do cache completo. Fecha quando: o desenho cobre a atualização CPU
  necessária antes de uma nova marca que exceda a sincronização por uso, tanto por chave quanto por extensão provada;
  o teste inclui região antes baixada e escrita CPU não segurada. Corrigir também a definição do caminho exato:
  zerar apenas a janela de marca não torna a janela de sincronização exata.

- **[B] CL-B8 — o passo 3 amplia o limite de comandos sem a decisão que o autorizaria.** O quarto limite de 15.15,
  aceito pelo usuário, era **a primeira leitura** fora da janela; as escritas posteriores na página conhecida ficavam
  cobertas. Agora seriam ignoradas em toda leitura. Exemplo: uma palavra de comando fora da janela, escrita pela GPU
  antes do corte em duas utilizações, fica A0 nas duas submissões e deveria receber A1 na segunda leitura; sem marca,
  bit ou proveniência ali, o desenho mantém A0 de novo. Isso estende uma falha inicialmente limitada a toda a sessão.
  7.9.22 registra o relaxamento dos dados CPU/shader, mas não autoriza esse novo escopo de comandos; `AGENTS.md` 4/4.1
  preserva comandos exatos. Não reabro os quatro limites já decididos: este é um mecanismo e escopo novos do delta.
  Fecha quando: o desenho preserva a garantia posterior à primeira classificação ou apresenta uma decisão explícita
  para esse novo limite de comandos, com o seu alcance, observabilidade e condição de retirada. Não basta chamar a
  ampliação de herança de 7.9.22. O caso além da janela deve distinguir primeira e segunda leitura, e não apenas
  mudar as duas expectativas para A0. O "Pare se" do Bananza é útil, mas não prova essa propriedade nos demais jogos.

- **[D] CL-D6 — distinguir notificação segurada, aplicação e leitura nos testes do `Subtract`.** O caso de CL-B2
  sem escrita CPU continua resolvido no desenho: um download isolado não subtrai a proveniência. Já
  `HandleRasterizerWrite` chama `OnCPUWrite` só para a primeira escrita segurada de uma página; as seguintes vão ao
  coletor, e `CachedWriteMemory` as aplica depois (`core/memory.cpp`, `gpu_thread.cpp`, `GPU::InvalidateGPUCache`).
  Alternativa: detalhar os testes (b–d) com duas palavras da mesma página, aviso segurado ainda pendente, aplicação
  antes da leitura positiva e produtor GPU posterior sobre a mesma faixa; conferir bytes vizinhos, A1 após download
  sem CPU-write e a reinserção após limpar o memo. Não tratar cache invalidation sem escrita como novo escritor CPU.

- **[D] CL-D7 — custo de esvaziar o memo por escrita CPU.** `RangeMemo<1024>::Clear` preenche 1.024 entradas; a regra
  "depois de um Subtract" pode fazê-lo até quando nenhum byte de proveniência foi removido, sob a trava comum.
  Alternativa: explicitar o caminho sem interseção e medir esse custo no FE, além das entradas positivas. A retirada
  dos positivos falsos não demonstra por si que o novo custo por aviso CPU cabe no orçamento.

- **[D] CL-D8 — graus da causa e aceite.** Os logs confirmam a frequência e o custo de 15.22; não demonstram que
  **nenhuma** GPU write atinge as páginas do ring. `past_window` prova alcance fora da marca em algum binding, e uma
  CPU write pode coexistir com escrita real da GPU. A primeira frase causal de 15.23 deve manter o grau de hipótese
  forte de 15.22. Na medida, os ~40 ms/s da frente do Ocarina não são uma regressão medida de 4% no tempo de quadro:
  comparar o CSV de `cut` e `off` na mesma cena. Manter também o aceite de 15.13/15.9: Bananza `cut`/`off`, cauda e
  conferência C4 com `EDEN_LIST_DIAG=cmd`, além da imagem; não reduzir o gate a "o chão apareceu".

**Referência conferida:** Fritchii `4f5c531`, `MarkWrittenBuffer`, `Nx2NoteListWrite`, `Nx2NoteListHostWrite` e
`Nx2MarkGpuWritten`, extraídos da cópia arquivada fora da árvore. A descrição da marca em 15.23 confere; o histórico
registrado de `Nx2NoteListHostWrite` usa `WriteMemory`/`CachedWriteMemory`, não apaga no simples `OnCPUWrite` segurado.
Isso não invalida por si a opção do delta, mas é uma diferença a testar, não equivalência já provada com a referência.
O reaproveitamento do cache, dos intervalos e dos harnesses serve à prioridade e à arquitetura; os dois [B] são de
contrato de comandos, não uma exigência de estrutura maior. Nenhuma implementação foi escolhida pelo revisor.

**Fora do delta:** nada crítico novo. CL-B5 continua devido no Windows, mesmo com o padrão provisório `off`;
CL-B7 exige conferir a linha efetiva, o contador e o fallback no diff, e CL-D5 exige o caso de duas sessões.

**Rodou:** sondagem `-O2`, 1 contraexemplo e 2 controles; leitura de 15.23 contra 15.21/15.22/15.13/15.15/7.9.22,
dos hooks CPU e da referência arquivada; conferência das linhas de 4 logs da rodada (sem recalcular o saldo);
`docs-check`, `code-index --check` e `git diff --check`. Reaproveitados os índices `findings.md`/`code-index.md`, o
extrator de `storage-cache-harness` e os helpers da sondagem de 15.21. **Não rodou:** suíte, mutações, sanitizers,
MSVC/GPU/jogos/A-B: só desenho, sem implementação nova e sem motivo para repetir 15.18. Nenhum código ou dado real
alterado. Próximos ids: CL-B9/D9. Só os bloqueantes voltam como delta; deixas são decididas pelo planejador.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.18 Relato: etapa 1 do consumidor de command lists escritas pela GPU (codador, 2026-11-14; `73a8ed9..1ca0dfb`)

```text
Item: consumidor de command lists GPU, etapa 1 (15.12, 15.13 com 15.15, 15.17). Commits: `73a8ed9..1ca0dfb` (8 commits). Relato: `gpu-produced-data-plan.md` 15.18.
Harnesses: gpu-written-lists-harness (novo): 30 casos / 10.079.004 asserções, -O2 e ASan+UBSan com _GLIBCXX_ASSERTIONS, ordem declarada e sementes 11 e 12; policy-harness: 69 casos / 986 asserções nos 6 binários, mais os processos de scenarios.py, verde; gpu-contract-harness: 33 casos × 4 regras × 2 modos de host, -O2 (2000 aleatórias / 200 forçadas), TSan e ASan+UBSan (200 / 20), "ALL EXPECTATIONS MET" nos três; back-stats-harness: 12 de 13 casos, o que falha é preexistente (o mesmo caso falha na base `2c04ac5`; contagens por nível acertadas para 7, 18 e 42 depois do rebase sobre `73a8ed9`); command_list_diag.cpp compilado à parte: 20 casos / 243 asserções.
Mutações: gpu-written-lists-harness 38 de 38 derrubadas por asserção (páginas 13, composição 9, registro 16), controle 0 de 9, 0 de 12 e 0 de 9; policy-harness 153 de 153 (5 novas da entrada gpu_written_lists), controle verde; regra cut no gpu-contract-harness: 2 de 2 à mão (ignorar o bit sync como corte; nunca esperar), cada uma derrubada por 5 casos; caso C4 do cmd: falha sem a mudança do cmd.h (1 asserção).
msvc-check: sobre `73a8ed9`: 24 arquivos, 23 verificados, 1 não verificado (`range_sets.inc`, só dentro do includer, verificado pelo `buffer_cache.h`), 0 achados.
Não compilou na nuvem: dma_pusher.cpp, gpu_split.cpp, buffer_cache.h (templates), vk_rasterizer.cpp, core.cpp; back_thread_stats.cpp só dentro do back-stats-harness. O command-list-harness não compila desde `84c9e69c` (preexistente: fakes do FrontState), por isso o teste puro do cmd rodou à parte.
Só o Windows confirma: o aceite de 15.8, 15.9 e 15.13 (Bananza no túnel, Fast, cut contra off, com e sem EDEN_LIST_DIAG=cmd; FE na praça contra a âncora; Ocarina andando) e o primeiro número, entradas positivas por segundo no Bananza (linha "GPU-written command lists (15.13)").
Custo esperado: por entrada de command list em todo jogo com split (uma tradução e uma leitura atômica por página, e a comparação do corte); por binding gravado em todo jogo (memo e Add no RangeSet; Bananza ~40 mil/s); espera por entrada com bit sync; dreno por entrada positiva. Medida: a do aceite, com a linha básica nova e a completa do registro.
Lacunas locais decididas: as 10 da lista abaixo.
Parei por: fim da entrega.
```

- **Inscrição das páginas de lista pela frente, não num `Defer` (desvio de forma de 15.13 passo 3).** Uma entrada pode
  ter milhares de páginas e o `Defer` só leva carga fixa e trivialmente copiável. A inscrição acontece em
  `BufferCache::ReadGpuWrittenList`, sob a trava do cache, depois do `DrainBack` completo do caminho positivo (a exceção
  de `AGENTS.md` 4): a trás está parada, então é o mesmo ponto do anel em que o `Defer` rodaria, e a inscrição vem antes
  da composição (o "Pare se" de 15.13 não se aplica). O planejador decide se aceita. (verificado no código)
- **O corte vale para a própria entrada que tem o bit `sync`:** a espera vem antes de decidir essa entrada, como no
  Lichii (`NoteSync` antes da decisão). Uma entrada retomada não marca o corte de novo. (verificado)
- **15.13 passo 4, "faixas de `gpu_modified_ranges` entram na proveniência na primeira leitura":** sem passo próprio,
  porque 15.15 passo 1 já põe na proveniência toda faixa que entra em `gpu_modified_ranges` (os dois `Add`). (verificado)
- **Efeitos nas páginas de lista:** `MarkRegionAsGpuModified` e `gpu_modified_ranges.Add` (os dois de 15.13 passo 3), sem
  `QueueDownload` (o download assíncrono das fences não está no desenho; o flush da entrada positiva usa os dois).
- **Faixas além da janela** num `Common::RangeSet` (`past_window`), não num bitmap; a página sai dele quando vira página de
  lista. O log do quarto limite sai uma vez por página, até 64 linhas; o do reuso da CPU, até 16 (contador sempre).
- **Fonte C4 no diagnóstico `cmd`** (`cmd.h`: os vetores de fonte passam de 3 para 4) para a conferência (2) do aceite
  separar as entradas positivas; teste novo no `command_list_diag.cpp`.
- **Só no caminho sem leitura segura** (`use_safe` falso): a leitura segura (sem split) já baixa e lê a memória.
- **Linhas do relatório:** a básica no grupo `split` (15.8 passo 8 pede nível básico), a do custo do registro no completo.
  `GpuWrittenPages::Mark` devolve as palavras lidas e `Common::RangeSet` ganhou `IntervalCount` (`iterative_size`) para o
  contador de intervalos de 15.15 passo 2.
- **Regra `cut` no `gpu-contract-harness`:** a expectativa padrão é a de `exact-drain`; os 11 casos em que só um WFI (ou
  nada) separa o produtor da busca ficam informativos (15.12: o produtor pode ou não aparecer) e falham sob `cut`; quatro
  variantes com o bit `sync` passam. Tabela em `tools/gpu-contract-harness/README.md`. Resultado de cada caso antigo contra
  `exact-drain`: passam nas duas `small_args_new_page`, `other_channel`, `resume_inside_entry`, `syncpoint_before_gpu`, os de download pendente e os de escrita segurada; falham só sob `cut` (`WordMismatch`, informativos) `first_write`, `no_dependency`, `cpu_reuse`, `two_producers`, `producer_after_wait_new_page`, `partial_page_write`, `remap`, `never_arrives`, `never_arrives_continue`, `stale_empty_transfer`, `stale_two_pages`; `cpu_reuse_no_hold` e a escrita parcial com upload por página falham nas duas, como esperado.
- **Surpresa:** a mutação que tirava o recorte das faixas de página de lista sobreviveu porque
  `Common::RangeSet::ForEachInRange` já recorta (`range_sets.inc`); o recorte redundante saiu do registro.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.26 Parecer do delta de CL-B6 e CL-B8 sobre `0712b59b` (revisor, 2026-11-14; caixa 41)

**Veredito:** aprovado, **desenho do delta 15.25**. [B] abertos neste desenho: nenhum. CL-B6 e CL-B8 fechados no
recorte solicitado; implementação, revisão do diff e aceite de CL-B5 continuam devidos. O padrão permanece `off`.

- **CL-B6, itens 1, 2 e 6:** a regra `sync_now >= mark` antes de cada marca fecha o contraexemplo marca16/sync8 de
  15.24, tanto com janela em `0` quanto com extensão provada. A primeira utilização do quadro deixa de ser a única
  que pode enviar A1 na parte marcada: a sincronização por uso cobre essa parte antes de ela virar sujeira/proveniência.
  A região apenas no alcance deixa de receber marca e não provoca mais o download de CL-B6. Correto valer também
  em `off`: o defeito de devolver bytes antigos por uma marca maior que a sincronização é do cache, independente
  deste consumidor. `SynchronizeAndMarkStorageBinding` já recebe `is_written` e sincroniza antes de chamar
  `MarkWrittenBuffer`; `BindMultiRangeStorage` sincroniza cada segmento antes de marcá-lo. A implementação deve
  preservar essa ordem e os testes (b–d) a conferem, incluindo CPU write segurada e não segurada.
- **Proveniência sem `Subtract`:** a retirada não reabre CL-B2. Uma leitura CPU que baixa A1 continua sem apagar a
  faixa usada na composição. CPU write anterior à submissão encontra o host atualizado antes da nova marca; se seu
  aviso foi segurado, a aplicação existente por `InvalidateGPUCache`/`CachedWriteMemory` vem antes do consumo da lista,
  e `GPU::OnCPURead` também aplica esses avisos antes do flush. Se já não há sujeira, a composição lê a memória atual.
  A falsa proveniência volta a ser inofensiva nesse caso, como 15.15(4). Isso não amplia as garantias para reuso CPU
  posterior à submissão nem para os demais limites já declarados. Nenhum código novo foi executado nesta conferência.
- **CL-B8, itens 3 a 5:** 15.25 registra a decisão explícita do usuário para ignorar bytes além da marca em toda
  leitura, com observabilidade, opção exata e retirada em qualquer jogo. Não trato mais essa ampliação como herança
  implícita de 7.9.22. Com o item 2, a chave da marca em `0` leva junto a sincronização da marca inteira; se houver
  alcance provado menor, a marca cobre a prova. O critério de retirada e a chave estão também em `plan.md` 4. O aceite
  mantém comparações no mesmo build, cauda e C4 no Bananza; não equivale a apenas ver o chão.
- **Segundo bitmap, thread e lifetime:** reaproveitar `GpuWrittenPages` significa leituras/marcas atômicas e reset
  antes dos produtores da sessão, no mesmo ponto de `SessionGpuWrittenPages().Clear`. O produtor do cache, sob sua
  trava, marca o alcance; a frente só o consulta depois da espera do corte. O acquire de `consumed` ordena ambas as
  marcas anteriores ao corte. O memo pertence ao produtor e só poupa a marca idempotente desse bitmap; não elimina
  efeitos de escrita, download ou a consulta da frente. São os mesmos donos e a mesma publicação do bitmap anterior,
  sem acesso da frente a cache/scheduler após espera parcial. Nada neste mecanismo exige travar o cache para ler bits.

- **[D] CL-D9 — alcance do contador novo.** A condição do item 3 é por entrada: `!written.Any(entry) &&
  reach.Any(entry)`. Ela observa entradas totalmente sem bit de escrita. Uma entrada de duas páginas, primeira com
  bit de escrita e segunda só com bit de alcance, não conta, embora a segunda possa cair no limite aceito. Bits
  pegajosos e páginas parcialmente marcadas também não são uma prova por byte. Sondagem nova com os bitmaps reais:
  2 cenários, a entrada só no alcance conta; a mista não conta, apesar de sua segunda página estar só no alcance.
  Não reabre a decisão: é o alcance da condição escolhida, semelhante ao limite de detecção de CL-D4. Alternativa:
  explicitar no texto do contador/log e no teste (a) que zero não prova ausência de bytes ignorados em entradas
  positivas; se ampliar a detecção, manter sua granularidade e o custo declarados.

- **[D] CL-D10 — custo dos mecanismos novos, separado do custo de consumir entradas.** O segundo bitmap acrescenta
  512 KiB, seu memo e consulta por página de entradas negativas; marcar o alcance inteiro volta como observação, não
  como proveniência. A memoização poupa faixas repetidas, não garante acerto. O item 2 acrescenta varredura do tracker
  em todos os modos. A partida do Ocarina contra a ponta anterior cobre o caso conhecido, mas `cut`/`off` do mesmo
  build cancela esse custo comum nos outros jogos. Alternativa: conferir o contador do item 2 também no FE/Bananza;
  se ele agir, incluir esses jogos na comparação contra a ponta anterior. Registrar marcas poupadas/palavras lidas
  do bitmap observador permite conferir o custo já estimado em 15.9. Nada disso foi medido neste delta de desenho.

**Fora do delta:** nada crítico novo. CL-B7 e CL-D5 a D8 não foram reabertos; suas decisões em 15.25 serão conferidas
no diff. Aprovação do desenho não fecha CL-B5 nem aprova o consumidor `cut` em jogo.

**Rodou:** leitura de 15.25 contra os dois [B] de 15.24, dos caminhos de sincronização/marca, avisos CPU e abertura de
sessão; sondagem `-O2` do contador, 2 cenários com `GpuWrittenPages` real; `docs-check`, `code-index --check` e
`git diff --check`. Reaproveitados `findings.md`/`code-index.md` e o cabeçalho existente; nenhuma ferramenta ou teste
permanente criado. **Não rodou:** sondagens anteriores, harnesses, mutações, sanitizers, MSVC/GPU/jogos/A-B: só desenho,
sem mudança de implementação e sem motivo para repetir o já relatado. Nenhum código ou dado real alterado.
Próximos ids: CL-B9/D11. Deixas são decididas pelo planejador; não pedem nova rodada de desenho.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.30 Parecer do diff do delta sobre `d8f515e` (revisor, 2026-11-14, data local; caixa 42)

**Veredito:** aprovado, **diff `73b4387..d8f515e`**, contra 15.25 com 15.27. [B] novos no diff: nenhum.
CL-B6/B8 atendidos na implementação; CL-B7 corrigido, com a verificação isolada abaixo; CL-D5 e as decisões de
CL-D6 a D10 conferidas. **CL-B5 continua pendente do aceite nos jogos**; padrão `off` preservado. Este parecer
não autoriza retornar a `cut` nem avançar ao `main` sem os gates aplicáveis.

- **Fidelidade verificada:** `PlanNativeStorageUse` eleva `sync_now` até `mark` quando `written`, antes do `Claim`;
  o chamador sincroniza antes da marca em qualquer política. Os marcadores e a proveniência recebem só a marca;
  o alcance vai ao segundo bitmap, com memo separado e sem efeitos de sujeira. Download e CPU write não subtraem
  proveniência. O caso marca16/sync8, os controles e os avisos CPU segurados estão nos testes de 15.28; a leitura dos
  testes e das mutações confere com o mecanismo, sem repetir suas execuções. O multi-range mantém sincronização
  de cada segmento antes da marca. Os resets de ambos os bitmaps precedem a criação da GPU; os indicadores são
  zerados por `BeginSession`. `ClassifyEntry` mantém a decisão por entrada, inclusive o misto aceito em 15.27.
- **CL-B7 e a dúvida de 15.29:** `BindRasterizer` limita `lists_cut` pela capacidade do rasterizador; o cache comum
  desliga o registro no OpenGL. Um backend com suporte que retorna `nullopt` entra no erro de
  `DmaPusher::ProcessGpuWrittenEntry`, conta com estatísticas ligadas, escreve log mesmo com elas desligadas e
  retorna `false`; `Step` então usa sua fonte anterior. O `ConsumerOn` do codador cobre a seleção, não esse ramo.
  Para verificá-lo sem afirmar que o DmaPusher compilou, extraí **sem alterar o corpo** o bloco `if (!read)` do
  fonte usando `block` de `tools/storage-cache-harness/extract.py`. A sondagem usa `LogBudget` real, resultado de
  leitura opcional, contador e logger substitutos. **3 cenários passaram**: `nullopt` com estatísticas on/off e
  sucesso como controle. **3 mutações compiladas falharam por asserção**: retirar o incremento, retirar a chamada de
  log e trocar o retorno para sucesso. Nenhuma falha de compilação foi contada como mutação derrubada. Isso verifica
  a decisão desse bloco; não executa `ReadGpuWrittenList`, `Step`, renderer ou GPU reais.

- **[D] CL-D11 — cadência do log difere do texto fechado.** O fechamento pedia uma linha por página no observador e
  uma por sessão no `nullopt`. `NoteReachedEntry` usa orçamento global por ocorrência (16 primeiras, depois potências
  de dois), e o erro usa orçamento de 4 primeiras e potências de dois. Uma mesma página pode repetir e uma página
  nova pode não aparecer. Os contadores e avisos existem; não é o silêncio de CL-B7. Alternativa: decidir e declarar
  a amostragem real ou ajustar a deduplicação/cadência ao fechamento, sem alterar a condição por entrada de CL-D9.

- **[D] CL-D12 — conservar a prova do ramo de erro no harness.** A sondagem do revisor cobre agora o que faltava à
  parte pura, mas é transitória. Alternativa: incorporar a extração do bloco real ao harness existente, ou ampliar
  a integração do `command-list-harness` quando suas fakes forem reparadas, conservando os três controles negativos.
  Não apresentar `ConsumerOn` como cobertura de log, contador ou do retorno de `ProcessGpuWrittenEntry`.

- **[D] CL-D13 — perfil da rodada e teto do orçamento.** `Native storage windows` é `Storage/Full` em
  `back_thread_stats.cpp`; em `base` não imprime normalmente, embora o roteiro pedisse esse contador em todos os
  jogos. O primeiro esvaziamento também o consome: sua ausência não prova zero. **Roteiro corrigido neste commit**
  para `base full` em todos os braços, incluindo a âncora, mantendo a mesma instrumentação na comparação; o registro
  do segundo bitmap também fica visível. O aceite usa o teto vigente de **3% por item em tempo de quadro** e saldo
  cumulativo de **10%**, em cada jogo afetado (`AGENTS.md` 4), não o antigo 5%. `cut`/`off` mede o consumidor; a regra
  de sincronização comum aos dois precisa da comparação anterior prevista em 15.27. Não há medida nova neste parecer.

**Fora do diff:** nenhuma falha crítica nova. O `command-list-harness` quebrado e o caso de back-stats que falha na
base continuam limites relatados em 15.18/15.28; não foram reproduzidos nem considerados verdes. A aprovação
preserva os quatro limites declarados, inclusive a decisão explícita de CL-B8, e as demais pendências de produto.

**Rodou:** leitura do diff completo, fechamento, relato e linha da validação; sondagem nova `-O2` do ramo de erro,
3 cenários e 3/3 mutações por asserção; `docs-check`, `code-index --check` e `git diff --check`. Reaproveitados os
índices, os testes existentes, `LogBudget` e o extrator do storage-cache; nenhum harness permanente paralelo criado.
**Não rodou:** harnesses/mutações/sanitizers já relatados em 15.28 (sem motivo para repetir), MSVC, DmaPusher/cache
completos, Vulkan/GPU/jogos/A-B (fora da nuvem). Revisor alterou só documentos. Próximos ids: CL-B9/D14.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.34 Ocarina com o delta e o ajuste que falta: a escrita da CPU apaga a palavra da GPU (planejador, 2026-11-15; rascunho para o revisor; sobre `e2787ab`)

**Rodada (medido, uma partida por braço, `full` nos dois, `e2787ab`):** Ocarina na sacada, `off` 19,4 FPS e imagem certa;
`cut` 18,1 FPS e **pedras brilhantes** (relato do usuário), ~345 positivas/s, 15 páginas de lista, **~135 escritas da CPU/s
sobre palavras da GPU** em páginas de lista (escritas de 8 bytes no deslocamento `0x030` de páginas espaçadas, como
`0x16bdcf030`, `0x16be0d030`). Bananza: `off` 28,0, `cut` 20,2 FPS (o custo de 15.33 se confirma no mesmo nível).
Regra de sincronização (15.25 item 2): 0/s nos dois.

**Leitura (hipótese forte):** a CPU do jogo reescreve palavras de páginas de lista **depois** da submissão (o limite
"reuso da CPU", contado e agora com imagem errada). A composição põe nesses bytes a memória atual (nova demais: comando de
outro quadro) no lugar da cópia da submissão. Com `off`, a cópia é usada e a imagem fica certa.

**A referência trata isso e nós tiramos (verificado em `docs/reference/fritchii-v5.8.4-4f5c531`, `buffer_cache.h`,
`WriteMemory` → `Nx2NoteListHostWrite` → `Nx2MarkListWords(..., false)`):** uma escrita da CPU aplicada ao cache de
buffers apaga as palavras inteiras que ela cobre do conjunto "escrito pela GPU" da página de lista; a entrada depois lê
essas palavras da cópia. É o `Subtract` de 15.23 passo 2, retirado em 15.25 item 6 pela dedução de que o caso não
divergia; o revisor apontou a diferença em 15.24 ("Referência conferida"). A rodada derruba a dedução de 15.25 item 6:
**retirada**.

**Ajuste (delta de 15.25, como a referência):**
1. Uma escrita da CPU **aplicada** ao cache de buffers (`WriteMemory` e `CachedWriteMemory`, os mesmos pontos da
   referência; não o aviso segurado de `OnCPUWrite` antes de aplicado) que cruza uma **página de lista** tira da
   proveniência as palavras de 4 bytes **inteiras** que cobre (uma palavra parcial fica). Fora de página de lista, nada.
2. Só quando algo saiu, a memoização da proveniência é esvaziada (a próxima escrita da GPU na faixa entra de novo).
   Custo: uma consulta ao conjunto pequeno de páginas de lista por escrita aplicada (CL-D7 fica nesse custo).
3. O contador de reuso continua contando antes da retirada; o texto passa a dizer que a palavra apagada sai da cópia.
4. Nada mais muda (marca, corte, dreno, composição, limite de 15.25 item 3).

**Testes (ampliar `gpu-written-lists-harness`):** a sequência da rodada: GPU escreve P, entrada submetida com A0, a CPU
aplica A1 sobre P depois da submissão, leitura positiva consome A0 da cópia (mutação: não apagar derruba); palavra
parcial fica; escrita da CPU fora de página de lista não mexe; GPU escreve de novo depois e a composição usa a GPU
(memo esvaziado; mutação derruba); os casos de 15.21 e 15.24 continuam verdes.

**Aceite:** Ocarina na sacada sem as pedras com `cut`; o resto como 15.25. O custo do Bananza (~28%) segue aberto para o
filtro de 15.33.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.35 Parecer do desenho sobre `c53f9493` (revisor, 2026-11-14, data local; caixa 44)

**Veredito:** bloqueado. [B] deste desenho: **CL-B9 e CL-B10**. A direção de retirar proveniência na aplicação,
por palavra e em página conhecida segue a referência e responde ao defeito observado; falta fechar o significado dos
avisos que chegam aos dois hooks. Não escolho a implementação nem reabro marca, corte ou os limites já aceitos.

- **[B] CL-B9 — `WriteMemory` não prova que houve nova escrita da CPU.** O item 1 trata sua chamada como um novo
  escritor, mas o mesmo método é usado em invalidações. Verificado no código: `GPU::Impl::InvalidateRegion`
  (`gpu.cpp:415–424`) com `preserve_gpu_writes=true` faz `FlushRegion` seguido de `OnCacheInvalidation` quando há
  sujeira; `RasterizerVulkan::OnCacheInvalidation` chama `buffer_cache.WriteMemory` (`vk_rasterizer.cpp:1430`). Se a
  região já está limpa, `TryCacheInvalidation` também o chama (`:1464`). Essas operações podem preservar/informar
  estado sem fornecer novos bytes CPU; a API não exige que uma gravação tenha substituído a palavra.
  Contraexemplo: página já de lista; A0 submetido; GPU produz A1 antes do corte; flush baixa A1; invalidação de
  preservação chama `WriteMemory`; o `Subtract` proposto apaga a proveniência; fetch consome A0 em vez de A1, embora
  a memória ainda tenha A1. Não é primeira classificação, remapeamento, retomada ou reuso CPU posterior à submissão:
  **não houve nova escrita CPU nesse roteiro**. É a perda de proveniência de CL-B2, agora por um novo caminho.
  **Sondagem:** corpo real de `WriteMemory` extraído, com a retirada de 15.34 modelada no ponto de entrada; `RangeSet`
  e `Compose` reais, cache/tracker/download substitutos. Sem escrita CPU, consumiu **160, esperado 161**. Controle
  preservando a proveniência consumiu 161; controle com CPU rewrite real e retirada consumiu A0=160, como o ajuste
  pretende. A chamada e a ordem dos hooks foram conferidas por leitura; não executei a GPU real nem afirmo ocorrência
  desse contraexemplo no Ocarina do usuário. Fecha quando: o desenho diferencia aplicação de novos bytes CPU de
  invalidação/preservação sem novo escritor, diz quais chamadores podem retirar e acrescenta esse caso ao teste de
  CL-B2. Se o hook comum for mantido, sua origem/contrato precisa resolver a distinção antes de ir ao codador.

- **[B] CL-B10 — a regra “palavra parcial fica” não está definida para avisos segurados arredondados.** O item 1 e
  seu teste falam em cobertura completa de 4 bytes; porém `CachedWriteMemory` recebe a faixa aplicada, que pode ser
  maior que a escrita original. `GPUDirtyMemoryManager::BuildTransform` arredonda ao grão, `Deliver` entrega o grão,
  e `GPU::InvalidateGPUCache` envia essas faixas ao rasterizador. **Sondagem com o gerenciador real**, grão padrão
  de 4 B: `Collect(base+1, 1)` e `Collect(base, 4)` entregam ambos `(base, 4)` no `Gather`. Os hooks escolhidos não
  conseguem distinguir esses dois históricos só pelo endereço/tamanho aplicado; no modo de 64 B a perda é maior.
  Não basta testar uma chamada direta com tamanho 1 no helper: ela não representa a aplicação segurada real.
  Fecha quando: definir se “parcial” se refere à gravação original ou à faixa de aplicação arredondada e como isso
  afeta as palavras retiradas. Se a garantia for sobre a gravação original, o desenho deve dizer de onde vem essa
  informação; se for sobre a aplicação, explicitar que uma gravação original parcial pode retirar a palavra inteira
  e conferir o efeito na composição/vizinhos. O teste deve atravessar `Collect`/`Gather` com escrita parcial e inteira,
  além do caminho não segurado. É lacuna do contrato e do teste de aceitação, não imposição de outro mecanismo.

- **[D] CL-D14 — custo maior que uma consulta ao conjunto de páginas.** No ramo positivo há interseção/alinhamento,
  `Subtract` e o esvaziamento de 1.024 entradas do memo. No negativo, preservar o caminho de conjunto vazio evita uma
  busca no FE sem páginas de lista. Alternativa: declarar o custo completo, garantir que só se limpa o memo quando
  algum byte de proveniência realmente sai e medir o caminho aplicado; a contagem de reuso não é uma medida desse
  custo. Mantém-se o teto de 3% por item e saldo de 10%; não há medida nova aqui.

**Referência e escopo conferidos:** Fritchii `4f5c531`, `WriteMemory`, `CachedWriteMemory`, `Nx2NoteListHostWrite` e
`Nx2MarkListWords`: o aviso aplicado passa pelo mutex de páginas, só páginas de lista participam, e a retirada usa
`ceil(begin/4)` até `floor(end/4)`. A referência não apaga no aviso segurado de `OnCPUWrite`. Isso confirma o algoritmo
de palavras, não prova que todos os nossos chamadores são escritores nem recupera a precisão perdida no coletor.
Somente download, sem esses avisos, continua sem apagar proveniência; uma nova GPU write tem de repor a faixa mesmo
se o memo conhecia a mesma chave. Os testes de 15.21/15.24 e os controles de CL-B2 continuam obrigatórios.

**Fora do desenho:** nenhuma falha crítica nova independente. Imagem errada no Ocarina e custo do Bananza continuam
no aceite de CL-B5/15.33–15.34; não se aprovam produto nem padrão `cut`. A causa exata das pedras e a ordem da escrita
CPU contra cada submissão permanecem hipótese forte do planejador, não demonstradas pelas sondagens desta revisão.

**Rodou:** leitura de 15.34 contra 15.25, 15.24 e os chamadores de cache; referência arquivada extraída fora da árvore;
2 sondagens novas `-O2`: CL-B9 (1 sequência, 2 controles) e coletor real de CL-B10 (2 históricos); `docs-check`,
`code-index --check` e `git diff --check`. Reaproveitados os índices, `block` do storage-cache, `RangeSet`, `Compose`
e o stub de `device_memory_manager.h` do list-diag; nenhuma ferramenta permanente paralela criada. **Não rodou:**
harnesses anteriores, mutações, sanitizers, MSVC, cache/renderizador completos, GPU, jogos/A-B: só desenho, sem delta
implementado e sem motivo para repetir execuções já relatadas. Nenhum código ou dado real alterado. Próximos ids:
CL-B11/D15. Só os dois [B] voltam como delta; CL-D14 é decisão do planejador, conferida no diff.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.28 Relato: delta da etapa 1, CL-B5 a B8 (codador, 2026-11-15; `73b4387..d8f515e`)

```text
Item: consumidor de command lists GPU, delta de 15.25 com 15.27. Commits: `73b4387..d8f515e` (6 commits). Relato: `gpu-produced-data-plan.md` 15.28.
Harnesses: gpu-written-lists-harness 36 casos / 12.782.616 asserções, -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12; storage-cache-harness 32 casos nos 18 binários (-O2 e ASan, estatísticas off/on/verify, 3 sementes); `[storage-ranges]` pelo ir_suite 11 casos / 815 asserções; policy-harness 69 casos / 986 asserções e scenarios.py verdes; back-stats-harness 13 de 14, o que falha é o preexistente da base (perf_report, 15.18).
Mutações: gpu-written-lists-harness 43 de 43 (páginas 13, composição 10, registro 15, classificação 4, sincronização da marca 1), controles 0; storage_caps_mutants 2 de 2 novas; à mão: storage-cache sem o `max` derruba o caso novo (31 de 32), back-stats sem zerar `known_pages` derruba o caso novo de duas sessões.
msvc-check: sobre `baba9da`: 18 arquivos, 18 verificados, 0 achados.
Não compilou na nuvem: dma_pusher.cpp, buffer_cache.h (templates, fora das partes extraídas), vk_rasterizer.h/.cpp, core.cpp; back_thread_stats.cpp só dentro do back-stats-harness e do storage-cache-harness.
Só o Windows confirma: o aceite de 15.25 (FE, Ocarina e Bananza com cut e off no mesmo build; a partida do Ocarina contra a ponta anterior pelo item 2) e o contador do item 2 no FE e no Bananza (15.27, CL-D10).
Custo esperado: item 2 em todo jogo e com qualquer política (varredura do tracker na marca além da janela; contador na linha Native storage windows); com cut, o segundo bitmap por binding escrito (memo) e uma segunda leitura atômica por página de entrada negativa.
Lacunas locais decididas: as 5 da lista abaixo.
Parei por: fim da entrega.
```

- **Casos antigos do `gpu-written-lists-harness` que mudaram de expectativa** (todos no `gpu_written_registry.cpp`):
  "bits take the whole reach, provenance the known range" virou "bits and provenance take the mark, and only it"
  (15.25 item 1: sai o alcance inteiro); "a write over a list page is applied whole, every time" virou "a write over a
  list page adds only its mark" (sai a aplicação nas páginas de lista); "the fourth limit, a list page first read with
  bytes past a window" saiu (sai o `past_window`; o limite agora é o contador do item 3, caso de (a)); "what a write
  reports" e "Clear forgets" perderam a faixa inteira e ganharam o conjunto de alcance. As mutações do mecanismo
  removido saíram com ele (`past-window-*`, `list-piece-*`, `memo-spares-list-effects`, `bits-get-the-window-only`).
- **Testes (b), (c), (d) e (e) de 15.25** rodam num modelo pequeno do cache (memória do jogo, buffer do host, bytes sujos
  pela CPU e pela GPU, avisos segurados) em volta do `PlanNativeStorageUse` real, do registro e da composição reais, no
  `gpu_written_registry.cpp`; a mutação sem o `max` derruba (b). O caso (f) está no `storage-cache-harness` e no
  `[storage-ranges]`; (g) só na parte pura (`ConsumerOn`): o ramo `nullopt` do `DmaPusher` não tem teste na nuvem
  (o `DmaPusher` não compila aqui e o `command-list-harness` segue quebrado, preexistente); (h) no `back-stats-harness`.
- **`NativeStorageUse::sync_for_mark`** (bytes que a regra do item 2 acrescentou) para o contador, testado no puro.
- **Onde o alcance entra:** `SynchronizeAndMarkStorageBinding` chama `NoteGpuReach` com o alcance inteiro depois da
  marca (os dois `BindHost*StorageBuffers`); os outros marcadores marcam o que ligam, então alcance = marca neles.
- **CL-B7:** o cache de buffers decide pelo `IS_OPENGL` (o único backend com cache de buffers e sem consumidor), o
  `DmaPusher` pelo `SupportsGpuWrittenLists` do rasterizador; a linha de aviso sai no `BindRasterizer`, uma por sessão.
- **Texto do exato** (15.25 item 4): a nota do modo `cut`, a linha `[NativeStorage] windows`, `env-switches.md` e as
  linhas de log do item 3 dizem `EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0`.
- **Surpresa:** a etapa 1 (`5a2c363`) mudou a assinatura do `MarkWrittenBuffer` sem acompanhar as `fakes` do
  `storage-cache-harness`, que não compilava no `dev` (achado na linha de base deste delta; o relato 15.18 não rodou
  esse harness). O commit 1 acertou as `fakes` e o 2 voltou a assinatura.

### 15.29 Leitura da entrega pelo planejador (2026-11-15; sobre `1ee53b5`)

Veredito: segue para o revisor. Conferi no diff, sem rodar nada: `PlanNativeStorageUse` com `written` faz
`sync_now = max(sync_now, mark)` antes do `Claim` do resto, e `SynchronizeAndMarkStorageBinding` sincroniza antes de
marcar (`789e714`); o contador do item 3 é por entrada, com o texto de 15.27, e as linhas usam `Common::LogBudget`, que
recomeça por sessão (`def0f46`, `d11ab9a`). Lacunas locais aceitas as cinco. **Para o revisor:** o ramo `nullopt` do
`DmaPusher` (CL-B7) só tem teste na parte pura (`ConsumerOn`); e o orçamento por item passou a 3% (`AGENTS.md` 4,
usuário, 2026-11-15), que vale para o aceite de 15.25.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.37 Parecer do delta de CL-B9 e CL-B10 sobre `54ae5aab` (revisor, 2026-11-14, data local; caixa 45)

**Veredito:** aprovado, **desenho 15.36**, no recorte dos dois bloqueantes. [B] abertos neste desenho: nenhum.
CL-B9 e CL-B10 fechados; implementação, revisão do diff e aceite nos jogos continuam devidos. Padrão `off` preservado.

- **CL-B9:** a retirada deixa de estar em `WriteMemory` e passa aos caminhos identificados de escrita CPU:
  `OnCPUWrite` não segurado e aplicação em `CachedWriteMemory`. `OnCacheInvalidation`, `TryCacheInvalidation` e
  `InvalidateRegion` continuam podendo informar/preservar estado sem retirar proveniência. Portanto o roteiro
  A0 submetido → GPU A1 → download → invalidação preservadora mantém a faixa e compõe A1; não reabre CL-B2.
  A aplicação de um aviso segurado continua ordenada no caminho existente antes do consumo. Não se deve antecipar
  a retirada para o simples aviso `OnCPUWrite` que devolve `true`. A origem deve permanecer distinguível mesmo
  quando `CachedWriteMemory` delegar ao `WriteMemory` comum: a invalidação não passa a herdar esse efeito.
- **CL-B10:** agora a regra define expressamente a cobertura: exata no ramo não segurado, aplicada no ramo segurado,
  já arredondada pelo coletor e unida por página. Assim os dois históricos que a sondagem mostrou indistinguíveis
  podem ter o mesmo efeito sem prometer distinção que o hook não possui. Uma gravação original parcial pode retirar
  uma palavra inteira, ou as palavras cobertas pelo grão de 64 B; uma faixa aplicada parcial só retira palavras
  completas. Os testes atravessam `Collect`/`Gather` nos dois grãos, além do caminho exato, e conferem composição e
  vizinhos. Isso atende a condição de fechamento de 15.35; não exige precisão original que o desenho não promete.
  A consulta continua restrita às páginas de lista e o memo só é esvaziado depois de remoção real; nova GPU write
  na mesma chave deve repor a proveniência. Os controles de download sem escrita e de 15.21/15.24 permanecem.

- **[D] CL-D15 — corrigir a igualdade alegada entre host e cópia.** Em CL-B10(b), “o mesmo dado que a aplicação
  deixou no host” não vale em geral. Se a entrada guardou A0 e a CPU aplicou A1 depois da submissão, o host contém
  A1, enquanto a regra proposta escolhe A0 da cópia — precisamente o efeito buscado para o reuso observado. A
  semântica está definida, portanto isto não reabre CL-B10. Alternativa: dizer que o arredondamento é o mesmo da
  aplicação, mas a **origem escolhida para os comandos** passa a ser a cópia submetida; os valores podem diferir.

- **[D] CL-D16 — não há um único chamador sintático de `CachedWriteMemory`.** O Vulkan o chama em
  `OnCachedWrites` e também no wrapper singular `OnCachedWrite` (`vk_rasterizer.cpp`). Os dois são caminhos de aviso
  de escrita em cache, distintos das invalidações comuns; isso não derruba a classificação do desenho.
  Alternativa: trocar “único chamador” por “família de aplicação de avisos CPU, singular ou em lote” e conferir os
  dois wrappers no diff, mantendo a retirada no cache sob sua trava, sem duplicá-la na delegação ao método comum.

**Fora do delta:** nada crítico novo. CL-D14 foi decidido em 15.36 e será conferido no diff, sem nova rodada de desenho.
O aceite da imagem do Ocarina e o custo do Bananza continuam abertos em 15.33/15.34; a aprovação não os fecha e não
aprova o filtro futuro. Não reabri marca, sincronização, corte, composição ou limites já decididos.

**Rodou:** só leitura do delta 15.36 contra 15.35, dos dois wrappers de avisos CPU e das invalidações comuns;
`docs-check`, `code-index --check` e `git diff --check`. Reaproveitados os índices e as sondagens registradas em
15.35, sem executá-las de novo. **Não rodou:** sondas, harnesses, mutações, sanitizers, MSVC/GPU/jogo/A-B: só desenho,
sem implementação nova nem suspeita que justificasse repetição. Nenhum código ou dado real alterado pelo revisor.
Próximos ids: CL-B11/D17. Deixas são decididas pelo planejador; não voltam como desenho.

<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.39 Relato: a escrita da CPU aplicada retira palavras da GPU nas páginas de lista (codador, 2026-11-15; `f2250d1..3f9f82b`)

```text
Item: consumidor de command lists GPU, ajuste 15.36 com 15.38. Commits: `f2250d1..3f9f82b` (3 commits). Relato: `gpu-produced-data-plan.md` 15.39.
Harnesses: gpu-written-lists-harness: puros 40 casos / 13.004.027 asserções (eram 36), ganchos do cache (`cache_hooks.cpp`, novo) 6 casos / 275.168 asserções; os dois em -O2 e ASan+UBSan com _GLIBCXX_ASSERTIONS, ordem declarada e sementes 11 e 12. back-stats-harness: 14 de 15; o caso "figures" (`cases.cpp:657`, linha do PrepareCounter no perf_report) falha igual na base `f2250d1`.
Mutações: registro 8 de 8 novas derrubadas por asserção (grupos list, registry, classify e sync-covers-mark inteiros, controle 0 de 13 e 0 de 18); ganchos do `buffer_cache.h` real (`hooks_mutants.py`, novo) 10 de 10, controle 0. O grupo pages para em erro do executor na base: `memo-clear-keeps` procura `slots.fill`, o cabeçalho tem `table.fill` desde o rename do `slots`; não corrigi (fora do pedido).
msvc-check: 6 file(s): 6 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s). Com -Dslots= -Dsignals=public -Demit=: `gpu_written_registry.h` e `back_thread_stats.h` limpos; `buffer_cache.h` e `buffer_cache_base.h` dão os mesmos 16 erros da base (`slots` em `device_memory_manager.h` e `contiguous_run_cache.h`, `logging.h`, `macro_turing.h`), nenhum nas linhas mudadas.
Não compilou na nuvem: o resto do template de `buffer_cache.h` (os quatro ganchos compilaram extraídos); `back_thread_stats.cpp` só pelo back-stats-harness (GCC, -w).
Só o Windows confirma: o build MSVC; Ocarina na sacada sem as pedras brilhantes com `cut`; FE e Bananza sem mudança de imagem.
Custo esperado: nenhum caminho por draw, report ou dispatch; um teste por escrita da CPU não segurada e por faixa aplicada (com `off`, um bool; com `cut` sem páginas de lista, o conjunto vazio). Medida que falta: a linha completa do registro (buscas, retiradas, µs/s) no Ocarina e no Bananza com `cut`.
Lacunas locais decididas: helper `NoteCpuWriteApplied` no cache; `MeetsListPages` no registro para medir só o que busca; contadores sob `Enabled()`, como os outros da linha completa; teste da fiação por extração dos corpos reais (como o upload-staging-harness), com o stub de `device_memory_manager.h` do list-diag-harness.
Parei por: fim da entrega.
```

- **Para o planejador, ramo não registrado do `OnCPUWrite`:** segui o texto ("ramo não segurado ... antes do seu
  `WriteMemory`"): a escrita sobre região sem buffer (`!is_dirty`, devolve `false` sem `WriteMemory`) não retira. O
  `CachedWriteMemory` retira logo na entrada, antes do seu `return` de região não registrada, porque o desenho fala da
  faixa que ele recebe. Uma proveniência de página de lista sobre região sem buffer (buffer apagado depois da marca)
  ficaria nesse ramo; não vi ocorrência, e decidir isso é escopo.
- **Grão 64:** o coletor junta as duas escritas da página (0x30 e 0x51) numa faixa só, `(page, 0x80)`; o caso confere isso.
- **União por página do `gpu.cpp`:** não coberta; junta faixas já alinhadas ao grão, então as palavras inteiras não mudam.

- **Delta de 15.40 (codador, 2026-11-15; `3f5fcd4..ed352d6`):** o ramo `!is_dirty` do `OnCPUWrite` chama
  `NoteCpuWriteApplied` antes do `return false`. Ganchos 7 casos / 316.169 asserções (caso novo: região sem buffer,
  escrita depois da submissão, consome a cópia), puros 40 / 13.004.027, nos dois builds e três ordens; `hooks_mutants.py`
  11 de 11 (nova: `no-retire-on-unregistered-write`), controle 0; msvc-check 1 arquivo, 0 achados.

### 15.40 Leitura da entrega pelo planejador (2026-11-15; sobre `40d3653`, integrado no `dev`)

Veredito: correto no que faz; falta um ramo. **Integração:** os três commits de código entraram no `dev` reescritos só na
mensagem, com o prefixo `[EMULATOR CODE]` que faltava (`d3ea121`, `314be98`, `9285c64`; árvore idêntica à do branch),
e o relato em `6b9685e`. O mutante `memo-clear-keeps` foi acertado para `table.fill` (mecânico; 1 de 9 casos o derruba,
controle 0). Conferido: `gpu-written-lists-harness/run.sh` verde (40 casos puros e 6 dos ganchos, nos dois builds e três
ordens).

**Decisão sobre a lacuna do relato (o ramo não registrado de `OnCPUWrite`): retira também.** 15.36(a) fala do ramo não
segurado, e uma escrita sobre região sem buffer é não segurada: vai direto à memória do jogo. Se a página de lista
guardou proveniência (o buffer foi apagado depois da marca), a composição leria da memória o byte novo da CPU, o mesmo
defeito do Ocarina. Delta ao codador: a retirada antes do `return false` desse ramo, com o caso nos ganchos e a mutação.

<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.8 Desenho fechado, etapa 1 (planejador, 2026-11-14; sobre `508f4a4`)

Substitui 15.2 a 15.4 para o codador. 15.1, 15.5 e 15.7 continuam valendo como contexto. **Decisão de forma:** o
parecer mostrou que a cópia (etapa B de 15.2) precisa de três protocolos que não existem aqui (posição do escritor,
canal pendente, staging não coerente: CL-B3 e CL-B4). Para chegar a "rápido e correto" sem codar contrato aberto, o
item vai em duas etapas: **etapa 1, este fechamento**, exata, síncrona e sem staging, usando só contratos que já
existem (`DrainBack` e o download de `FlushRegion`); **etapa 2**, a cópia, com desenho próprio que fecha CL-B3 e CL-B4
para ela, e **só se** a medida da etapa 1 no Bananza ficar abaixo da meta (`AGENTS.md` 1). O custo da etapa 1 é medido
antes (CL-D1). O que a referência faz e por que não foi seguido de uma vez: ela tem a cópia como caminho normal; aqui
ela espera a medida porque a forma síncrona pode já bastar e custa três contratos a menos.

**O corte (resposta a CL-B1).** A versão que uma entrada consome é a do corte: o último **ponto de espera do host**
antes dela no mesmo canal. Pontos de espera: acquire de semáforo e acquire nativo (o puller já faz `DrainBack` neles:
`ProcessSemaphoreAcquire`, `CanResumeNativeAcquire`), o acquire de `FenceAction` (`ProcessFenceActionMethod`, hoje sem
espera) e a entrada com o bit `sync` (`DmaPusher::Step`, hoje só com `sync_memory_operations`). Grau: **hipótese da
referência**, não demonstrada aqui: o Lichii decide pelo mesmo corte ("the GPU fetches the list after that work only
past a host-level wait (NoteSync)", `dma_pusher.cpp` em `87d84d5`; os pontos são os mesmos quatro, `NoteSync` em
`puller.cpp` e `dma_pusher.cpp`). Trabalho mandado depois do corte e antes da entrada não tem ordem garantida contra a
leitura da lista no console; o resultado dele é indefinido lá, e aqui ele pode ou não entrar (ver "positivo"). **O que
derrubaria:** a ferramenta de 13 (`EDEN_LIST_DIAG=cmd`) mostrar diferença entre as palavras executadas e a referência
coerente numa entrada do Bananza tratada por este caminho.

1. **Bits** (`video_core/gpu_written_pages.h`, puro, novo; ampliar o teste do Lichii): um bit por página de 4 KiB do
   espaço de dispositivo (34 bits, 512 KiB), atômico, pegajoso na sessão. Escritor: a trás. **Marca conservadora:**
   no `MarkWrittenBuffer` e no espelho da cópia (os dois `gpu_modified_ranges.Add`) e, para o storage gravável, com a
   faixa **inteira** do binding, não `use.mark` (a chamada de `SynchronizeAndMarkStorageBinding` passa as duas faixas;
   só os bits usam a inteira). Zerados no começo de cada sessão de emulação, no mesmo ponto em que a sessão de saúde
   começa (R5, `core`), com a trás parada. Segundo conjunto, igual: **páginas de lista**, que a frente marca quando lê
   uma entrada positiva.
2. **Espera do corte** (`GpuSplit`, novo, pequeno): no ponto de espera que hoje não drena (acquire de `FenceAction`,
   entrada `sync`), a frente guarda `cut_target = write_position` (membro do split, só da frente). Antes de decidir uma
   entrada, se `cut_target > consumed_cache`, a frente espera `consumed >= cut_target` com o mesmo laço de `Drain`
   (`WaitForBack`, `Publish` antes), sítio de dreno novo `DrainListCut`. Correto mesmo com `consumed` publicado em
   blocos: a trás publica tudo quando esvazia, e esperar além do alvo só custa tempo. Uma espera por corte no máximo
   (depois dela `consumed_cache >= cut_target`). `cut_target` volta a 0 em `Start` e em `Stop` do split (as posições
   zeram lá). Sem split, nada a esperar. A frente não segura trava de cache nesse ponto.
3. **Negativo** (nenhuma página da entrada tem bit): depois do passo 2, todo produtor anterior ao corte já foi
   processado pela trás e marcou os bits; a entrada segue como hoje (cópia da submissão ou leitura atual).
4. **Positivo** (alguma página tem bit), com a política em `exact`: `DrainBack` (sítio novo `DrainGpuWrittenList`). Com
   a trás parada, a frente usa o rasterizador (exceção de `AGENTS.md` 4) e:
   a. pega, sob a trava do cache de buffers, as faixas de `gpu_modified_ranges` que cortam a entrada (antes do flush,
      que as apaga);
   b. `FlushRegion` da entrada, só no cache de buffers (o download existente, com a barreira e a invalidação do
      contrato 7.7: CL-B4 não se aplica a esta etapa);
   c. **compõe as palavras (resposta a CL-B2):** base = cópia da submissão da entrada; os bytes dentro das faixas de
      (a) vêm da memória já baixada. Entrada sem cópia da submissão (retomada, adiada): a memória inteira depois do
      flush, como o caminho de hoje para essas entradas, agora com flush. Uma escrita da CPU depois da escrita da GPU
      já tira a faixa de `gpu_modified_ranges` (invalidação do cache de buffers), então a composição pega a palavra da
      submissão: é H0 + A1 do exemplo de CL-B2. Várias páginas e retomada: a composição é por byte, sem corte por
      página; o endereço é traduzido na hora da decisão (remapeamento entre a submissão e a execução fica como hoje,
      declarado).
   d. marca as páginas como páginas de lista e processa as palavras compostas.
5. **Janela de storage e lista** (o resto de CL-B1): quando a trás marca um binding gravável que cruza uma página de
   lista, ela acrescenta a `gpu_modified_ranges` a interseção da faixa inteira do binding com essas páginas, para que a
   janela de 7.9.22 não esconda bytes de lista do download. A primeira leitura de uma página antes de ela ser página de
   lista ainda pode ter bytes escritos fora da janela que o cache não conhece: **contador e linha de log por página**
   ("list page read before it was known: bytes outside the known writes possible"). Com a janela no modo exato de
   7.9.22 isso não acontece. É consequência declarada da mitigação de 7.9.22, não relaxamento novo de comando.
6. **Produtores fora do cache de buffers** (escritas dos engines na memória, como inline-to-memory e semáforos, e
   imagens): **não cobertos nesta etapa**, como hoje (não é regressão). A conferência de aceite com
   `EDEN_LIST_DIAG=cmd` no Bananza é o que detecta se algum deles alimenta uma lista; se aparecer, vira item.
7. **Política L4** `gpu_written_lists = exact | off`, padrão `exact`; `off` é o comportamento de hoje. `copy` entra com
   a etapa 2. Linha `[Policy] effective`.
8. **Contadores** (`BackStats::Enabled()`, nível básico): entradas positivas por segundo; esperas de corte e drenos de
   lista, com tempo (pelos sítios novos de dreno); bytes compostos da GPU; páginas de lista conhecidas; o contador do
   passo 5. Com as estatísticas desligadas, o caminho comum ganha só a consulta dos bits por página da entrada e a
   comparação `cut_target > consumed_cache` (CL-D1: o custo do negativo vai na partida do FE).

**Testes (amplia o que existe, como o parecer pediu):** (i) `gpu_written_pages.h` com os casos do teste do Lichii mais
borda de palavra, fim do espaço e zerar; (ii) a composição do passo 4c num cabeçalho puro, com oráculo independente nos
casos do modelo: escrita parcial, reuso da CPU (H0/H1), dois produtores, várias páginas, retomada sem cópia, escrita da
CPU depois da GPU; mutações que tiram a base da submissão, a faixa da GPU e a regra de retomada; (iii) a regra nova
(espera do corte, dreno no positivo, composição) entra como regra do `gpu-contract-harness` e roda os casos dele, entre
eles `no_dependency`, `producer_after_wait_new_page`, `cpu_reuse_no_hold` e escrita parcial: o relato diz o resultado
de cada um contra `exact-drain`; (iv) o `split` com `cut_target` e `Start`/`Stop` no harness de diagnóstico, se couber;
(v) `msvc-check` sobre `dma_pusher.cpp`, `puller.cpp`, `gpu_split.cpp` e `buffer_cache.h`.

**Windows (aceite):** Bananza no túnel, Fast, andando para os dois lados, `EDEN_BACK_THREAD_STATS=1`: (1) `exact`: chão
certo e sem lascas; (2) o mesmo com `EDEN_LIST_DIAG=cmd`: zero diferença nas entradas positivas; (3) `off`: sem chão
(controle). FPS e cauda de (1) contra (3). FE na praça contra a âncora no mesmo dia: entradas positivas (esperado zero),
esperas de corte por segundo e o saldo. Ocarina andando: os mesmos contadores e FPS. **Etapa 2** só se (1) ficar abaixo
da meta de `AGENTS.md` 1 com a espera da frente como causa.

**Pare se:** a cópia da submissão não existir para entradas que não sejam retomadas ou adiadas; o ponto de começo de
sessão não puder zerar os bits com a trás parada; ou a composição precisar de algo além do cache de buffers.

**Decisões sobre as deixas:** CL-D1 incorporada (contadores do passo 8 e a partida do FE). CL-D2 incorporada: em 14 e
15.1 a causa das lascas é **hipótese**; o aceite é a imagem mais a conferência com `EDEN_LIST_DIAG=cmd`, e uma cena
certa não prova o consumidor em geral.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.41 Parecer do diff sobre `ed352d6` (revisor, 2026-11-15; caixa 46)

**Veredito:** aprovado, somente o ajuste de 15.36 com 15.38 e o delta de 15.40
(`d3ea121`, `314be98`, `9285c64`, `ed352d6`), conferido na ponta `ec3c7e3`.
[B] abertos neste diff: nenhum. CL-B5 continua aberto no consumidor: a imagem do Ocarina e o custo do Bananza
não foram validados pelo ajuste; padrão `off`, sem aceite para `main`. Parecer do desenho: 15.37 no registro.

- **[D] CL-D17:** custo das retiradas ainda sem medida em jogo (hipótese de risco, não regressão demonstrada).
  Evidência (verificado): `buffer_cache.h`, `NoteCpuWriteApplied` (2055–2070), roda por escrita CPU aplicada;
  `gpu_written_registry.h`, `RetireCpuWrite` (163–170), pode subtrair intervalos e limpar o memo de 1.024 entradas.
  O cronômetro começa depois da primeira consulta a `MeetsListPages`, portanto o tempo da linha não mede o custo
  inteiro do hook. Alternativa: usar as retiradas/µs/s como localização e decidir pelo CSV do A/B já pendente em
  `windows-pending.md`, incluindo Ocarina e Bananza com `cut`; não deduzir ausência de custo do contador zero no FE.
- **Fora do diff:** nada crítico novo nos wrappers CPU, nas invalidações e na composição consultados.

**Rodou:** só leitura do diff, dos corpos extraídos e mutantes, dos wrappers singular/em lote sob a trava do cache,
das faixas de `RangeSet` e da composição; `docs-check`, `code-index --check`, `git diff --check`.
Contagens conferidas no relato 15.39 e no registro: 40 casos puros / 13.004.027 asserções e 7 ganchos / 316.169,
-O2 e ASan+UBSan, três ordens; 8 mutações novas do registro e 11 dos ganchos, controles 0; delta MSVC-check sem achados.
**Não rodou:** harnesses, mutações e sanitizers já relatados (sem divergência ou suspeita para repetir);
build MSVC, GPU, jogo e A/B indisponíveis na nuvem. Nenhum código alterado. Próximos ids: CL-B11/D18.

<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.22 Leitura da rodada e decisões sobre o parecer 15.21 (planejador, 2026-11-14)

**Rodada** (`logs/2026-11-14-gpu-lists-cut-614ff48/`; medido, uma partida por braço, sem repetição). Com `cut`
(`614ff486`, `EDEN_BACK_THREAD_STATS=3`):

| | positivas/s | frente nelas | drenos de lista | composto | páginas de lista | escrita da CPU sobre palavra da GPU |
| --- | --- | --- | --- | --- | --- | --- |
| FE, praça (7 a 8 FPS) | ~1.750 | ~860 ms/s | ~1.500/s, ~290 ms/s | ~9,3 MB/s | ~1.000 | ~4.600/s |
| Ocarina, sacada (17 FPS) | ~310 | ~40 ms/s | (não lido) | ~3 KB/s | 15 | ~120/s |

Com `off` (`ef6f5b90` com mudanças locais; sem estatísticas): o usuário relata FE e imagem do Ocarina de volta. **Leitura:**
no FE quase toda entrada é positiva e a frente passa 86% do tempo drenando, baixando e compondo; ~1.000 páginas de
lista e milhares de escritas da CPU sobre "palavras da GPU" por segundo dizem que o ring de comandos do FE é marcado como
escrito pela GPU sem ser (hipótese forte; casa com CL-B6 e com 15.20). As 64 linhas de "first read past a storage
window" no FE apontam para a marca pelo alcance do binding.

**Decisões:**
- **CL-B5:** aceito. Padrão de volta a `off` (`ba89719`, mecânico); `cut` continua selecionável e bloqueado. Não fecha o
  defeito: o consumidor continua aberto, com novo aceite (FE, Ocarina e o chão do Bananza).
- **CL-B6:** aceito. É a correção que vem primeiro; pede desenho de delta (contrato de memória: o que marca bit e
  proveniência, e o upload antes da marca), porque muda o que o desenho fechado diz em 15.13 passo 3.
- **CL-B7:** aceito; entra no mesmo delta (contador e linha quando o backend não tem consumidor).
- **CL-D5:** incorporada no delta (zerar os indicadores e os limites de log por sessão), em commit próprio.
- **Próximo:** o planejador escreve o desenho do delta aqui, com a pergunta que a rodada deixou: o que, no FE, marca as
  páginas do ring (produtor e caminho), lida no log `194539` e no código antes de desenhar.

### 15.33 Rodada do delta (planejador, 2026-11-15; `49fb2da`, partidas `223315` a `223902`)

**Medido, uma partida por braço, mesmo build sem mudanças locais.**

| | `off` | `cut` |
| --- | --- | --- |
| FE, praça (`base`) | 18,0 FPS | 18,05 FPS; 0 positivas/s; ~4.600 entradas/s só no alcance; 129 esperas de corte/s, ~400 ms/s da frente |
| Bananza, túnel | 28,5 FPS, 7.376 draws/quadro (`base`) | 19,9 FPS, 7.775 draws/quadro (`base full`); ~10.500 positivas/s, ~530 ms/s da frente nelas, drenos de lista ~390 ms/s; 99 páginas de lista; 0 entradas só no alcance |

**Leitura:**
- **FE: CL-B5 resolvido no FE.** Nenhuma entrada positiva (era ~1.750/s) e FPS igual ao `off` na janela (sem regressão
  demonstrada; uma partida). O contador do item 3 de 15.25 age como previsto (o ring está no alcance) e a espera de corte
  ocupa a frente sem custar quadro, porque no FE o limite é a trás. O `off` do build novo (18,0) não caiu contra o build
  velho (17,45): a queda suspeitada não aparece.
- **Bananza: o limite de CL-B8 não age** (0 entradas só no alcance); os ~400 draws/quadro a mais com `cut` são o
  terreno (hipótese forte; falta o relato do usuário de que o chão apareceu). **O custo não cabe:** ~30% de FPS (os
  braços diferem no nível de estatística, `full` contra `1`, que explica uma parte pequena). A regra da sincronização
  (item 2) não age no Bananza (0/s).
- **Falta:** Ocarina na sacada (`cut` e `off`, `base full`), o relato do chão e da imagem no Bananza, a partida com
  `EDEN_LIST_DIAG=cmd`, e o item 2 no FE (precisa de `full`).
- **Próximo:** baixar o custo do Bananza. Primeiro o filtro do Fritchii (15.13 passo 9: só a entrada que começa dentro
  dos dados de um método é candidata, com a conferência na trás das que pularam); se não bastar, a etapa 2 (cópia
  sem dreno). Desenho curto aqui antes do pedido.

### 15.43 Parecer do desenho sobre `5f27ed6` (revisor, 2026-11-15; caixa 47)

**Veredito:** aprovado, desenho 15.42. [B] abertos neste desenho: nenhum. CL-B5 continua aberto no consumidor;
a aprovação não prova a causa das manchas em jogo, não valida o custo e não muda o padrão `off`.

A chamada é segura **depois do dreno completo e antes de qualquer trava de cache**, sem publicar trabalho novo entre
ela e a leitura (verificado: `dma_pusher.cpp`, `ProcessGpuWrittenEntry`; `gpu_split.cpp`, `Drain` e `BackLoopImpl`).
`GPU::Impl::InvalidateGPUCache` reúne e aplica o lote antes de retornar; o próximo Gather da trás fica depois dele.
W1 não muda: a frente reúne, não coleta. A thread de fences faz `PopAsyncFlushes` sob as travas dos caches, mas não
reúne os gerenciadores; `SignalFence` é que chama `InvalidateGPUCache` na thread de gravação. P0 e a ordem dos lotes
ficam preservados nesse intervalo. Não chamar de dentro de `BufferCache::ReadGpuWrittenList`: seu wrapper já segura
`buffer_cache.mutex`, e `OnCachedWrites` precisa tomá-la novamente (verificado: `vk_rasterizer.cpp`, 1232–1238,
1359–1382). A referência `4f5c531`, `FlushGpuWrittenCommandListPages`, também aplica antes de tomar essa trava.
CL-B9/B10 não reabrem: a aplicação segue por `CachedWriteMemory`, com a faixa do coletor; `WriteMemory` permanece
sem retirar proveniência.

- **[D] CL-D18:** a primeira leitura positiva não promete a mesma retirada de palavras de uma página já conhecida.
  Evidência (verificado): `buffer_cache.h`, `ReadGpuWrittenList`, registra a página só dentro do wrapper; uma aplicação
  anterior ao wrapper encontra `list_pages` vazio e não retira (`GpuWrittenRegistry::RetireCpuWrite`). A memória pode
  preservar A1, mas a composição pode consumir A1 em vez da cópia A0. Alternativa: explicitar esse alcance no fechamento
  e testar separadamente página conhecida e primeira inscrição; qualquer mudança da ordem de inscrição é delta do
  contrato, não decisão local do codador. Não é bloqueante novo: 15.36 já restringiu a retirada às páginas conhecidas.
- **[D] CL-D19:** o modelo `cache_hooks.cpp` pode provar a sequência sem proteger a chamada nova em produção.
  Evidência (verificado): `extract_hooks.py` extrai quatro métodos do cache, nenhum dos chamadores depois do dreno.
  Alternativa: reaproveitar a extração para cobrir a orquestração escolhida e derrubar a remoção ou inversão da chamada
  real, além do teste de A1 na memória; preservar os controles de invalidação de CL-B9 e dos grãos de CL-B10.
- **Fora do desenho — [D] CL-D20:** aplicar um lote não impede escrita CPU posterior ou ainda em curso durante o
  download. Evidência (verificado): `memory.cpp`, `Write` (649–654), publica o aviso antes do `memcpy`; o dreno para a
  trás, não os núcleos CPU. É limite preexistente, independente deste ajuste (`gpu-contract-inventory.md` 7.1).
  Alternativa: limitar a garantia aos bytes cujo aviso e escrita já terminaram e foram aplicados; manter a causa em
  jogo como hipótese até o A/B, sem prometer resolver todas as perdas concorrentes.

**Rodou:** só leitura dos caminhos de Gather, aplicação, dreno, fences e travas; referência arquivada extraída em
`/workspace/work/review47-reference`; conferência das políticas e contadores nos dois logs de 15.42; `docs-check`,
`code-index --check` e `git diff --check`. Reaproveitados o harness e os índices existentes; nenhuma ferramenta nova.
**Não rodou:** harnesses/mutações/sanitizers já relatados (só desenho); build MSVC, jogo e A/B (Windows).
CL-D17 permanece para o custo global do novo Gather por positiva, especialmente no Bananza. Próximos ids: CL-B11/D21.


### 15.46 Parecer do diff sobre `cdb59d9` (revisor, 2026-11-15; caixa 48)

**Veredito:** aprovado. [B] abertos neste ajuste: nenhum. Faixa: `cf46821`, `cdb59d9`, relato `30d749f`;
conferida na ponta `668ad30`. A ordem de 15.44 e os limites CL-D20 estão preservados (verificado em
`RasterizerVulkan::ReadGpuWrittenList` e nos dois métodos do cache). A inscrição e a leitura têm travas separadas;
a aplicação fica entre elas, com a trás drenada. A extração agora cobre essa orquestração real, inclusive a primeira
inscrição, e os mutantes atingem sua ordem. CL-B9/B10 não reabrem.

- **[D] CL-D21:** a causa visual atribuída à perda de escrita foi retirada pelo planejador em 15.47; aprovação do
  mecanismo não confirma essa causa. Alternativa: usar a evidência atual de folhagem e recusas do tradutor; CL-B5 e o
  custo do Bananza continuam nos gates de produto, com `off` por padrão.
- **Fora do diff:** nada crítico novo. O contador não protege contra escrita CPU ainda em curso, limite de CL-D20.

**Rodou:** só leitura; conferidos 40 casos puros / 13.004.027 asserções e 10 ganchos / 351.477, dois builds e três
ordens, 16/16 mutações, MSVC-check 0 achados no relato 15.45. **Não rodou:** testes já relatados; MSVC/jogo/A-B
(Windows). Checks documentais no registro desta entrega. Parecer anterior do diff: 15.41 no registro.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.55 Parecer do diff dos contadores de custo sobre `f66ede3` (revisor, 2026-11-15)

**Veredito:** aprovado. [B] abertos: nenhum. Relato 15.53; não aprova o filtro nem a ausência de dreno.

- **[D] CL-D22:** download zero não prova ausência de produtor pendente na trás ou fora do cache de buffers
  (verificado: a consulta acontece depois do dreno e só conta suas cópias). Alternativa: usar a linha para escolher a
  investigação; qualquer regra de pular dreno precisa provar ordenação/publicação e ter desenho próprio.
- **Fora do diff:** nenhum defeito crítico novo. O retorno novo de `DownloadMemory` e a soma de bytes continuam
  sendo calculados sem estatísticas; seu custo não é zero por definição, e a linha do dreno inclui a publicação de
  `consumed`, como o relato declara (verificado nos corpos reais).

**Rodou:** só leitura da classificação compartilhada, do dreno, das cópias e da linha. Conferido no relato: 16 casos,
15 verdes, falha E2E preexistente; dois builds, três ordens; 3 novas mutações, 16 totais, controle sem E2E verde;
MSVC-check 0. **Não rodou:** testes repetidos, MSVC/jogo/A-B; falta a medida do Bananza. Próximos ids: CL-B11/D23.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.51 Dump da partida `cut` e pedidos propostos (sessão de apoio do usuário, 2026-11-15; sobre `725df8de`)

**Chegada `2026-11-15-ocarina-cut-430c392`** (partida `081947`, Ocarina, `cut`, cache de shaders frio, `dump_guest_shaders`):
no zip entraram só os 15 nativos recusados e os programas de task e mesh (44 arquivos; o resto da pasta estourava o teto
de 50 MiB e uma parte dos `.env` tem nome igual e conteúdo diferente do guardado, o que recusa a chegada inteira). O
usuário tem o zip completo (`dump_zelda.zip`, 3.005 arquivos). O log da partida não foi guardado em `docs/logs` (falta
de tempo da sessão; o usuário o tem).

**Medido nessa partida (cache frio, uma partida):** as mesmas quatro recusas gráficas de 15.50 (19, 7, 6 e 5 linhas) e 37
linhas de draw falhado; **nenhuma** recusa de handle de textura nem de expressão de tabela em buffer. Logo, com cache
frio, o que o tradutor recusa da folhagem são só os quatro programas; a hipótese de G1 (S18) nas plantas brancas não
tem evidência no log e só a comparação de IR dos programas aceitos a testaria.

**Pedidos propostos, na ordem (o planejador do item põe na caixa; um por vez):**

```text
Papel: codador. Item: folhagem do Ocarina com `cut`, recusas do tradutor nativo (15.50 A).
Classe: caminho curto de porte (AGENTS 4, forks primeiro); revisão do diff.
1. UP2UR (0x883) com máscara geral: `LowerUniformPredicateToRegister` (`lowering/predicate.h`) aceita máscara até 0x7f,
   destino zerado e, por bit k da máscara, UPk (bit 6-k de UniformPredicates) no bit k. Origem: Fritchii `nx2` f66ea63,
   `lower_to_maxwell.h`, case 0x883 (conferir na cópia `xDarkWindx/xFritchx` e no Lichii, que vence em conflito).
   Programa: `0400486024dec000_native_115d3fac00_rejected_at_410.bin` (task), palavras 3f057883 00000040 08000000 000fc400.
   Teste: essas palavras; máscara 1 igual a hoje; mutação no deslocamento. RECORD_REVISION e `fingerprint.sh write`.
2. `native return linkage mode` em `..._115d30f100_rejected_at_7110.bin` e `..._115d3ffc00_rejected_at_1bb0.bin`, e
   `native register shadowing mode` em `..._115d332600_rejected_at_21d0.bin` (MOV de cbuf 0xa02): dizer qual condição
   de `control_scope.h` / `operands.h` cada um quebra e o que a referência faz; porte se couber, senão parar e relatar.
Windows: Ocarina na sacada com `cut`, cache de shaders fora do lugar: zero `Native graphics shader rejected`; a árvore e
o arbusto das capturas de 2026-11-15 aparecem; dizer se as plantas distantes continuam brancas.
```

```text
Papel: codador. Item: custo do consumidor no Bananza (15.50 B). Classe: localizada (só estatística).
Acrescentar ao pedido de 15.48 item 1, na mesma linha básica: por entrada positiva, (a) o download achou faixa
modificada pela GPU na entrada (sim/não); (b) o `Drain` encontrou a trás com trabalho pendente (sim/não) e o tempo do
dreno separado do da leitura; (c) escritas da GPU por segundo que cruzam páginas de lista. Decide a metade barata de
15.50 B (página sem escrita nova não drena); se (a) for "não" na maioria, o desenho dela entra antes da cópia.
```

**Para o planejador de S18:** D1 à frente na fila do revisor; D2 e D3 atrás do Ocarina e do Bananza (15.50 C).


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.57 Custo do `cut` no Bananza: trabalho a mais contra mecanismo (planejador, 2026-11-16; `logs/2026-11-16-paralelo-f49ab9a/`, `195421` com `cut`, `195639` sem; nível 1; uma partida de cada)

**Pergunta do usuário:** sem `cut` o Bananza não desenha metade das coisas; comparar o quadro com e sem é justo?
**Não é.** O quadro com `cut` mistura dois custos, e só um deles é do mecanismo:
- **Trabalho de desenhar o que faltava:** draws por quadro 7.937 contra 7.529 (+5,4%); trás ocupada 30,2 contra
  28,8 ms por quadro (+1,4 ms, o mesmo que 408 draws × 3,8 µs). Não é custo do `cut`: é a imagem certa.
- **Mecanismo:** quadro 45,1 contra 33,1 ms (+12 ms); a trás fica ociosa 14,9 contra 4,3 ms por quadro. Na linha de
  15.53 (primeira vez no Windows): 14.966 entradas positivas/s; a frente gasta nelas 526 ms/s (~24 ms por quadro),
  dos quais 322 ms/s drenando a trás (todas as drenagens acharam a trás com trabalho).
- **Métrica justa (proposta, a confirmar pelo usuário):** o critério de 15.48 ("dentro de 3%") vale para o **mecanismo**:
  o tempo da frente nas listas e a trás ociosa a mais, por quadro. O trabalho a mais (trás ocupada, draws por quadro) é
  a imagem certa e não conta. Hoje o mecanismo custa ~12 ms por quadro no Bananza: o `cut` continua fora do padrão.
- **O que a linha diz do caminho (15.52):** 94% das entradas positivas começam dentro dos dados de uma macro do 3D, então
  o filtro do Fritchii não tira a maior parte. Só 7% dos downloads acharam bytes escritos pela GPU (1.042/s), o que
  aponta para B1 (página sem escrita nova não drena); mas os produtores do cache de buffers escrevem sobre páginas de
  lista 14.507 vezes/s, quase uma por entrada: uma regra de B1 apoiada nessas marcas pularia pouco. B1 pede desenho
  que diga com qual marca prova "nada novo" (CL-D22) antes de prometer ganho. Confundidor: a partida com `cut` usou
  `draw_sides=parallel` (efeito de ~1 ms, `draw-path-plan.md` 26.2).

### 15.60 LW-1 entregue (planejador, 2026-11-16; `3fa8b8f4..ffda7e61`; implementação por subagente, conferida por mim)

**Conferido no diff:** o caminho da foto em `DmaPusher::ProcessGpuWrittenEntry` não drena nem chama rasterizador ou
cache (só a tradução de página que a classificação já fazia); a foto é tirada depois do dreno, pela mesma regra de
`ReadGpuWrittenList`. **Decisões do implementador aceitas:** a geração sobe também em `WriteMemory` e na retirada de
`NoteCpuWriteApplied` (mais retomadas, nunca menos); a época mora na frente do split e anda em `Start` e `Stop`; com
`held_write_answer=lock` (não é o padrão) a escrita da CPU pode não mover a geração a tempo, então a leitura vira
`entry`, com aviso `[GpuListReads]`; `verify` compara também a entrada que acabou de tirar a foto. Hipótese aberta:
uma escrita da CPU que lê o bit do espelho logo antes do registro da página ser limpo (o `verify` mostraria).
**Rodou (relato):** gpu-written-lists 48 casos puros e 14 de ganchos, O2 e ASan, três ordens; mutações 10 da foto e
27 de ganchos derrubadas, controle 0; policy 87 casos e 8 mutações; back-stats 26 de 27 (falha de base); msvc-check 16
arquivos, 0 achados. **Não rodou:** compilação real de `vk_rasterizer`, `buffer_cache.h`, `back_thread_stats.cpp`; jogo.
**O Windows tem de mostrar:** na linha de 15.13, entradas compostas da foto perto das positivas, fotos perto dos cortes
(Bananza ≤ ~150/s), leituras fora da foto 0; `verify` com 0 diferenças no Bananza, no Ocarina e no FE; a frente nas
listas e o quadro contra `195421` e `194041`. **Risco:** o FE tem ~1.000 páginas de lista; se a foto custar mais que o
dreno, é o "derrubaria" de 15.59.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.53 Relato: contadores do caminho do custo no Bananza, parte (B) do lote (codador, 2026-11-15; `c8119ab..f66ede3`)

A parte (A) do lote (recusas do tradutor no Ocarina) **não foi feita nesta sessão**, por pedido do usuário ("somente os
contadores do Bananza"); continua em aberto na caixa.

```text
Item: consumidor de command lists GPU, 15.48 item 1 e 15.51 (a) a (c). Commits: `c8119ab..f66ede3` (1 commit de código) e o deste relato. Relato: `gpu-produced-data-plan.md` 15.53.
Harnesses: back-stats-harness: 16 casos (1 novo), -O2 e ASan+UBSan, ordem declarada e sementes 11 e 12: 15 passam nas 6 execuções; a falha é o caso E2E do perf-report ("PrepareCounter ... outside the level (basic)"), que falha igual na base `c8119ab` (15 casos, 1 falha; já registrada no validation-log em 2026-11-14, DP0).
Mutações: 3 de 3 novas derrubadas por asserção (cost-macro-inline-swapped, cost-drain-as-count, cost-not-taken), 16 de 16 no total; controle 0 de 15 (rodado com o caso E2E fora, numa cópia local do mutants.py: o mutants.py do repositório para no controle por causa da falha preexistente).
msvc-check: 9 file(s): 9 checked, 0 partial, 0 not checked, 0 failed; 0 finding(s).
Não compilou na nuvem: `dma_pusher.cpp`, `gpu_split.cpp`, `buffer_cache.h` (templates), `back_thread_stats.cpp` fora do harness; o harness compila o `back_thread_stats.cpp` real (linha do relatório).
Só o Windows confirma: os números no Bananza no túnel com `EDEN_POLICY=gpu_written_lists=cut` e `EDEN_BACK_THREAD_STATS=1` (linha básica "GPU-written command lists (15.13)", trecho "cost path (15.48, 15.51)").
Custo esperado: nenhum com as estatísticas desligadas (cada contagem e o carimbo novo estão sob BackStats::Enabled(); com elas ligadas, um carimbo a mais por entrada positiva e um MeetsListPages por escrita da GPU no cache de buffers). Caminho comum tocado sem mudar comportamento: o retorno de GpuSplit::Drain e de DownloadMemory/DownloadBufferMemory (valor novo, ignorado pelos outros chamadores) e a checagem de sujeira do payload de macro/inline, que passou a usar o helper.
Lacunas locais decididas: helper `DmaPusher::ClassifyEntryStart` (enum `EntryStart`) usado também pela checagem de sujeira, para o contador e a checagem não divergirem; entrada retomada não é classificada; (c) conta escritas, não bytes.
Parei por: fim da entrega (parte B).
```

- **Como ler a linha no Windows.** "starting inside a method's data N/s (3D macro M/s, compute inline K/s)": M + K é o
  que o filtro do Fritchii deixaria como candidato; N − M − K são entradas que começam em dados de outro método; o resto
  das positivas (menos as retomadas) começa num cabeçalho de comando. "download found GPU-modified bytes": se for pequeno
  perto das positivas, a metade barata de 15.50 B (página sem escrita nova não drena) pega a maior parte. "drain found
  the back with work" e "drain time": o tempo da frente sem o dreno e sem a aplicação das seguradas é o da leitura.
  "GPU writes over known list pages": produtores do cache de buffers apenas (`MarkWrittenBuffer` e o espelho de cópia
  DMA), os de fora não aparecem (15.13 passo 8).
- **Limite de (b):** "com trabalho" é `consumed` diferente da posição de escrita no início do dreno; como a trás publica
  `consumed` em degraus (a cada 4.096 palavras e quando esvazia), uma trás que já executou tudo mas não publicou conta
  como "com trabalho" (o dreno então é curto). O tempo do dreno separa os dois casos.
- **Limite de (a):** conta só o que o download do cache de buffers copiou (faixa marcada no rastreador e em
  `gpu_modified_ranges`); escrita da GPU por imagem ou engine fora do cache não aparece.
### 15.61 Rodada de `95b4c41`: LW-1 ganha no DK e perde no Zelda; a escolha passa a ser automática (planejador, 2026-11-17; `logs/2026-11-16-lw1-95b4c41/`; uma partida de cada, nível 1)

- **Conferência (`verify`):** 0 entradas com bytes diferentes no DK (16.650 comparadas/s), no Zelda (1.044/s) e no FE.
  O FE não tem entrada positiva nessa cena (0/s): o LW-1 não muda nada nele.
- **Velocidade, padrão (`211903`, `211559`) contra `195421`/`200944` e `194041` do mesmo dia:** DK 47,5 → 39,5 ms (21,1 →
  25,3 FPS); 16.949 de 17.000 entradas/s compostas da foto, 50 fotos/s, frente nas listas ~474 → 206 ms/s. **Zelda 45,6 →
  55,7 ms (21,9 → 18,0 FPS)**: só ~3,5 entradas por foto, 259 fotos/s de ~163 KB, frente nas listas 140 ms/s (era 96),
  ~0,5 ms por foto. **Hipótese:** a foto baixa as 41 páginas de lista e espera a GPU terminar o que escreve em página que
  a entrada não pede.
- **LW-1b, desenho curto (classe contrato, dentro de 15.59):** modo `auto`, o novo padrão de `gpu_list_reads`: por corte,
  a frente usa a foto ou a leitura por entrada conforme o **custo medido por entrada** em cada uma (média móvel do
  tempo da frente nas listas dividido pelas entradas, por modo); fica no mais barato e, a cada 64 cortes, prova o outro
  modo num corte para atualizar a média. Critério escrito e contado (`AGENTS.md` 4, sugestão por comportamento
  observado, sem jogo citado): linha com cortes em cada modo, trocas e o custo médio de cada um. `cut` continua forçando
  a foto e `entry` a leitura por entrada. **Feito no `dev` (LW-1b):** `ReadModeChooser` (puro, ticks injetados, média 1/8, intervalo de prova 64 x razão entre as médias, limitada a 1..16,
  prova a cada 64 épocas com entrada na razão 1), relógio `BackStats::Stamp` (rdtsc, funciona sem estatísticas); o custo da época
  inclui a foto retomada e não inclui os comandos; o modo é decidido na primeira entrada positiva da época e vale nela. **Esperado:** Zelda de volta a ~45 ms, DK mantendo ~39,5. **Derrubaria:** a
  troca oscilando a cada prova (custos próximos), ou o Zelda não voltar.

### 15.62 Rodada de `69cb66f`: o `auto` mede errado (planejador, 2026-11-17; `logs/2026-11-17-auto-69cb66f/`; uma partida de cada, nível 1)

DK `215023`: 42,2 ms (23,7 FPS), todos os cortes em `entry` (43/s, 0 em foto), custo por entrada medido 521 µs na foto e
326 na leitura por entrada; Zelda `215203`: 51,0 ms (19,6 FPS), 78 cortes/s em foto e 217 em `entry`, custo medido 218 e
5.010 µs. **Os custos não batem com 15.61** (foto ~7 µs por entrada no DK) e as razões saem invertidas: o defeito é a
medida (o que entra na amostra, a divisão por entradas ou a conversão), não a ideia. O usuário viu "começa no caminho caro
e demora a escolher". **Decisão do usuário:** fica como pendência ("depois otimizamos as picuinhas"); o `auto` segue padrão,
entre os dois modos fixos em cada jogo. **Para quem retomar:** conferir `ReadModeChooser::Note` e a amostra em
`ProcessGpuWrittenEntry` contra os números de 15.61 com um caso de duas épocas reais.


<!-- moved from docs/gpu-produced-data-plan.md -->

### 15.50 Segunda leitura: o que falta na folhagem do Ocarina e por que o `cut` custa (sessão de apoio do usuário, 2026-11-15; sobre `3b1c0c6`; só leitura de logs e de código)

(15.49 fica reservado ao relato da medida pedida em `inbox/coder.md`.)

**A. Folhagem do Ocarina: com `cut` o tradutor recusa quatro programas gráficos que o `off` nunca vê.**
**Medido** (logs guardados; três partidas `cut`: `232957`, `065936`, `074537`; duas `off`: `232830`, `065820`): com
`off`, zero linhas `Native graphics shader rejected` e zero `Native graphics draw failed`; com `cut`, as mesmas quatro
recusas nas três partidas e de 1.024 a mais de 4.096 draws falhados por partida.

| Programa (endereço em `074537`) | Instrução | Motivo | Palavras |
| --- | --- | --- | --- |
| `0x115d7fac00`, chave `6bf44a32799776dc`, **estágio 7 (`Task`)** | `0x410` | `native uniform predicate-to-register mode` (16 a 17 por partida) | `3f057883 00000040 08000000 000fc400` |
| `0x115d70f100` | `0x7110` | `native return linkage mode` | `02007950 ffff8ee0 03c3ffff 000fea00` |
| `0x115d7ffc00` | `0x1bb0` | `native return linkage mode` | `00007950 ffffe440 03c3ffff 000fea00` |
| `0x115d732600` | `0x21d0` (`0x370` em `ec3c7e3`) | `native register shadowing mode` | `00e97a02 01008900 00000f00 000fc400` |

**Leitura:** a folhagem é desenhada por pipelines de task e mesh cujas contagens a GPU escreve (por isso só existe com
`cut`), e parte desses pipelines falha na tradução. As capturas do usuário (2026-11-15: Vibeden `cut`, Fritchii v5.8.4,
Vibeden `off`) mostram dois defeitos, não um: (1) a folhagem de perto **não aparece nem com `cut`** (a árvore continua
seca, o arbusto não existe), o que casa com draws falhados (hipótese forte); (2) as plantas distantes aparecem brancas e
brilhantes (causa aberta: pode ser um passe que falta por recusa, ou textura errada num programa aceito). A referência
desenha as duas certas, então a pergunta de 15.48 ("o Fritchii desenha com cor?") está respondida: sim.
**Nenhum dos quatro programas está em `shaders.zip`** (conferido no manifesto): eles só são traduzidos numa partida com
`cut`, e nenhum dump veio de uma.

**O que fazer, em ordem:**
1. **`UP2UR` com máscara geral (caminho curto, porte; `AGENTS.md` 2).** `LowerUniformPredicateToRegister`
   (`lowering/predicate.h`) só aceita a máscara `1`; o programa de task usa `0x40`. O Fritchii (`nx2` `f66ea63`,
   `lower_to_maxwell.h`, `case 0x883`) aceita qualquer máscara até `0x7f`: zera o destino e, para cada bit `k` da
   máscara, põe `UPk` (bit `6-k` do registrador de predicados uniformes) no bit `k`. A forma de hoje é o caso `k = 0`.
   Teste: as palavras acima e a máscara `1` com o mesmo resultado de hoje; mutação no deslocamento.
2. **Dump numa partida `cut`** (usuário): Ocarina na sacada, `EDEN_POLICY=gpu_written_lists=cut`, `dump_guest_shaders`
   ligado, cache de shaders do jogo fora do lugar. Traz os quatro recusados e os programas dos draws que aparecem brancos.
   Com ele: as duas recusas de `return linkage` e a de `register shadowing` viram itens de `native-shader-gaps.md`, e
   `fingerprint.sh check` com a regra D1 de S18 diz se o índice dinâmico sem base (G1) atinge os programas da folhagem.
3. **Só depois, se as plantas distantes continuarem brancas com zero recusa:** captura do Nsight de um desses draws
   (`docs/measurement.md` 4).

**B. Custo no Bananza: o que custa é o dreno completo por entrada, não a leitura.**
**Medido** (`232700`, Bananza no túnel, `cut`): 13.669 positivas/s, 520 ms/s da frente nelas (38 µs por entrada), 442 kB/s
compostos, ou seja **~32 bytes (8 palavras) por entrada**, em 99 páginas: ~490 entradas por quadro, cada uma os
argumentos de um draw. **Verificado no código:** cada entrada positiva faz `split.Drain` completo, `InvalidateGPUCache` e
a leitura do cache (`DmaPusher::ProcessGpuWrittenEntry`, `RasterizerVulkan::ReadGpuWrittenList`). Como entre duas
entradas a frente manda os draws da anterior, o dreno seguinte espera esses draws: frente e trás andam em série ~490
vezes por quadro. A referência não drena (`Frizti/Fritchii` `nx2` `f66ea63`):
- `GpuSplit::WaitForWriters` espera só até `last_writer_position`, a posição do último trabalho **que escreve** (dispatch
  de compute, cópia de DMA) que a frente mandou; depois da primeira entrada do lote, as outras não esperam nada;
- `BufferCache::Nx2ReadListCopy` devolve `Synced` quando nenhuma escrita da GPU chegou à página desde a última
  sincronização (`synced_writes == writes`): a entrada lê a memória do jogo, sem tocar o cache;
- só a página reescrita usa a cópia feita pela trás logo depois do produtor (`Copied`), e a página escrita por draw
  espera o último ponto de sincronização (`WaitForSync`), não a fila inteira.

**Proposta de ordem para o custo (substitui a ordem de 15.48; o planejador do item decide):** a etapa 2 de 15.48 tem
duas metades de custo muito diferente, e a primeira não pede os protocolos de CL-B3 e CL-B4.
1. **Metade barata, "página sem escrita nova não drena":** a trás conta as escritas da GPU por página de lista (o passo 3
   de 15.13 já passa por lá) num contador que a frente lê; a frente guarda, por página, o valor da última leitura com
   dreno e o conjunto de proveniência daquele momento; a frente guarda também a posição do último trabalho que pode
   escrever pelo cache de buffers. Entrada positiva: espera a trás passar dessa posição (espera dirigida, como o corte de
   15.13 passo 1); se o contador das páginas não mudou, compõe da memória com a proveniência guardada, sem dreno, sem
   `InvalidateGPUCache` e sem download (não há download, então nada sobrescreve escrita segurada: 15.42 não se aplica);
   se mudou, o caminho de hoje. A retirada de 15.36 tem de mexer no mesmo contador. **Hipótese a medir antes:** quase
   todas as ~490 entradas por quadro caem no caso sem escrita nova (a GPU escreve as páginas uma vez por quadro).
2. **Metade cara, a cópia na hora do produtor:** só se o que sobrar do item 1 ainda passar de 3%.
3. **O filtro de `method_count`** (pedido em curso) continua útil como número, mas não ataca o dreno das entradas que
   são de fato da GPU; não deve decidir sozinho.

**Medida que decide o item 1 (acrescentar ao pedido em curso, mesma classe, só estatística):** por entrada positiva,
(a) o download achou faixa modificada pela GPU na entrada ou não; (b) o `Drain` encontrou a trás com trabalho pendente
ou não, e o tempo dele separado do tempo da leitura; (c) quantas escritas da GPU por segundo cruzam páginas de lista.
Se (a) for "não" na grande maioria, o item 1 resolve.

**C. Ligação com S18 (`native-shader-gaps.md`).** Conferido em `TryGetConstBuffer` e `Track` (`texture_pass.cpp`): com
`GetCbufU32(b, idx << s)` a função devolve `nullopt` e a busca em largura **desce pelo operando de offset** da leitura;
se o índice vem de storage, lança; se vem de outra leitura de cbuf, devolve essa leitura como se fosse o handle. O caso
do FE é isso (verificado pela leitura; o efeito na imagem é hipótese). É defeito da classe "funciona por acaso"
(`AGENTS.md` 5.2) no caminho comum, não só lacuna do Kirby: D1 merece passar à frente na fila do revisor, e D2/D3 (Kirby,
que não é jogo de referência e não chega ao jogo) ficam atrás do Ocarina e do Bananza pela ordem da seção 1. A contagem
do array dinâmico limitada pelo cbuf deveria ser o desenho, não o plano B: ler handle além do cbuf ligado não tem
sentido, e é o que segura o custo no FE.

### 15.59 LW-1: uma leitura por corte (planejador, 2026-11-16; desenho fechado; classe contrato; revisão em lote)

**Problema (medido, 15.57; Ocarina na mesma rodada):** cada entrada positiva faz `Drain` completo e lê pelo cache de
buffers (`DmaPusher::ProcessGpuWrittenEntry`, `BufferCache::ReadGpuWrittenList`). Bananza: 14.966 entradas/s, 136 cortes/s,
322 ms/s de dreno; só 7% das leituras baixam bytes novos. Ocarina: 1.192 entradas/s, 608 cortes/s, 96 ms/s na frente
(22 de dreno, o resto é a espera da GPU no download, que é LW-2).

**Por que pode (verificado no código e na semântica de 15.13 passo 1):** uma entrada com o bit de sync é a espera de
nível de host e marca o corte (`NoteListCut`); uma entrada sem ele não espera nada no hardware e só pode contar com o
que a GPU escreveu antes do último corte. O dreno por entrada dá mais do que isso (vê produtores depois do corte).

**Mecanismo:**
1. **Foto da frente** (`ListSnapshot`, cabeçalho puro em `gpu_written_list.h`): a época do corte em que foi tirada, as
   páginas de lista que cobre e, para elas, as faixas que o registro diz escritas pela GPU, com os bytes copiados.
2. **Entrada positiva com cópia da submissão** (as retomadas seguem como hoje): se a foto é da época atual, cobre todas
   as páginas da entrada e nenhuma escrita da CPU sobre palavra da GPU mudou o registro desde ela (geração atômica,
   aumentada onde hoje se conta `CPU writes over GPU words on known list pages`), a entrada é composta da foto pelo
   mesmo `Compose`, **sem dreno e sem cache**. Senão: dreno como hoje, o cache de buffers registra as páginas da
   entrada, baixa o que está sujo em **todas** as páginas de lista conhecidas, tira a foto nova e a entrada é composta
   dela.
3. **Política `gpu_list_reads = entry | cut | verify`**, padrão `cut` (decisão vigente de `plan.md` 4: conferência com
   zero diferença liga no `dev`). `entry` é o de hoje. `verify` decide como `cut`, compõe da foto, depois drena e lê
   como `entry`, usa o resultado de `entry` e conta as entradas com bytes diferentes (linha de erro limitada
   `[GpuListReads] verify difference`).
4. **Contadores** na linha de 15.13: entradas compostas da foto, fotos tiradas e por motivo (época nova, página fora,
   geração da CPU, sem cópia), bytes copiados para a foto.

**O que não muda:** a classificação por bits de página, a espera do corte (`WaitListCut`), o caminho das retomadas, o
caminho `off`. A frente continua sem consultar cache fora do dreno (`AGENTS.md` 4).

**Testes:** casos puros da foto (cobertura, composição igual à de `Compose` com o registro, página fora, época velha,
geração) com mutações; política no `policy-harness`; `msvc-check`.

**Esperado (hipótese):** Bananza, drenos de ~15 mil/s para ≤ ~150/s e a frente nas listas de ~24 para ~2 ms por quadro;
Ocarina, ~1 ms por quadro. **Portão:** `verify` com 0 diferenças nos três jogos que usam listas; ganho no Bananza
abaixo de 5 ms por quadro faz rever a hipótese antes de LW-2. **Derrubaria:** diferença no `verify` (um jogo que
depende de escrita da GPU sem sync); a foto custando mais que o dreno (páginas de lista demais).

**Depois (LW-2):** a espera da GPU no download (o resto do Ocarina): a cópia feita logo depois do produtor, como o
Fritchii (15.48 item 2), para a frente esperar só o tick dela.

### 15.63 Revisão das medidas de 15.61 e 15.62: as partidas eram curtas (planejador, 2026-11-17; mesmos logs)

**Retirada parcial de 15.61:** "Zelda 45,6 → 55,7 ms com a foto" está inflado. As partidas novas duraram ~60 s e ainda
estabilizavam: quadro médio por trecho de 10 s, `211559` 111 → 63,5 → 53,2 ms (caindo) contra `194041` 50,1 → 49,5 → 45,2
→ 44,9 (estável); o custo da trás por draw cai dentro da partida (13,9 → 11,1 µs) e na antiga é plano (10,9). O DK
também ainda melhorava (`211903`: 45,4 → 39,5 → 37,6 ms; antes 45,2 estável): o ganho dele é de pelo menos 4 FPS.
**O que fica medido no Zelda:** a frente gasta mais nas listas com a foto (140 contra 96 ms/s), ~2 ms por quadro; o
resto da diferença não se separa do aquecimento. **Não muda:** `verify` com 0 diferenças; `cut` como padrão; o defeito
de medida do `auto`. **Método daqui em diante:** Zelda e DK parados **60 s** depois de carregar, e o `perf_report`
precisa avisar quando o custo por draw do primeiro relatório difere do último (hoje só mostra o desvio).

### 15.66 Parecer do diff LW-1/LW-1c sobre `3c226016` (revisor, 2026-11-17)

**Veredito:** bloqueado. [B] aberto: LW-B1.

- **[B] LW-B1:** uma escrita parcial pode deixar a foto velha depois de terminar. Em `core/memory.cpp`
  `WriteBlockImpl`, o aviso chega antes do memcpy. `BufferCache::OnCPUWrite` sobe a geração antes do store, e
  `RetireCpuWrite` preserva a proveniência da palavra parcial. Se a foto for tirada nesse intervalo, ela contém
  o byte velho com a geração nova. Mesmo depois de a CPU terminar, `ListSnapshot::Decide` aceita a foto no
  mesmo corte. O limite CL-D20 admite escrita em curso durante a leitura; aqui a próxima leitura pode começar
  depois do store. Fecha quando o caminho rejeitar a foto velha nessa sequência sem perder a palavra parcial.
- **[D] LW-D1:** a rodada de 17/11 confirma a escolha observada do `auto` em Zelda e DK. A foto fixa custou 4,4 ms
  no Zelda (15.64); falta comparar o automático com `entry` no mesmo método, inclusive no Pokopia.
- **Fora do diff:** nada.

**Rodou:** uma sonda determinística de `Build/Decide/ComposeFrom` com geração e store intercalados (alias Boost não
usado, substituído localmente para compilar). **Não rodou:** integração de threads, MSVC ou jogo.

### 15.67 Delta de LW-B1 (planejador, 2026-11-18; `0649b3eb`, `8105a66a`)

- **Correção:** a escrita da CPU sobre palavra de lista sobe a geração no aviso e **de novo depois do store**
  (`NoteCpuOverwriteNotice`, `CompleteCpuOverwrite` em `gpu_written_list.h`; marca por thread). A foto tirada no
  intervalo fica com a geração do meio e `Decide` a recusa quando a escrita termina; a proveniência da palavra
  parcial não muda. Ganchos de conclusão em `core/memory.cpp` (`WriteBlockImpl`, `ZeroBlock`, `Write<T>`,
  `WriteExclusive`, caches de dados); o fastmem cai em `Write<T>` pela falta de permissão das páginas em cache.
- **A sequência do revisor virou caso** (falhava antes: `Decide` devolvia `Use` com o byte velho).
- **Aberto, declarado:** (1) `held_write_answer=lock` (não padrão): a escrita na página já segurada pula o aviso;
  (2) **`mirror`, o padrão:** corrida de registro, a resposta sem trava sai antes de a página virar de lista e o store
  cai depois da foto; fechar pede barreira em toda escrita coberta pelo espelho, não posta; (3) NCE (arm64) sem
  gancho; (4) `DeviceMemoryManager::Write<T>` não avisa (anterior ao LW-1).
- **Rodou:** gpu-written-lists 60 casos puros e 15 de ganchos ×3; mutantes 44/44 e 27/27; msvc-check 0 achados.
  **Não rodou:** os pontos de chamada de `memory.cpp` em execução; jogo.

### 15.68 Parecer do delta de LW-B1 sobre `32264541` (revisor, 2026-11-17)

**Veredito:** bloqueado. [B] aberto: LW-B1.

- **[B] LW-B1:** o segundo bump fecha a sequência de 15.66 quando `OnCPUWrite` observou a página de lista.
  No `mirror` padrão, a CPU pode observar `AllHeld` e parar antes de `CollectNotice`. A frente registra a
  página, junta os avisos disponíveis e tira a foto. A CPU então publica o aviso e completa o store.
  Como `plan.ask_locked` era falso, não houve `NoteCpuOverwriteNotice`; `CompleteCpuOverwrite` não muda a
  geração. A próxima entrada no mesmo corte pode usar a foto velha mesmo depois do store e antes de juntar
  o aviso. Limpar o bit no registro só afeta futuras consultas. Fecha com um caso que force essa ordem
  no caminho padrão e invalide a foto, ou com fallback que impeça seu uso nesse caminho.
- **[D] LW-D2:** o parecer da sequência com aviso cobre os ganchos que o executam. `lock` com página lembrada,
  NCE e escrita direta do gerenciador seguem fora dessa cobertura. Qualquer promoção que inclua esses caminhos
  precisa da mesma garantia.
- **Fora do diff:** nada.

**Rodou:** leitura do registro, do caminho CPU/foto e dos testes relatados. **Não rodou:** suites já executadas, Windows e jogo.


<!-- moved from docs/gpu-produced-data-plan.md -->

## 0. Resumo

1. **Problema do Bananza:** o terreno destrutível some em Fast. Com a releitura dos parâmetros de macro
   (`EDEN_GPU_HIGH_PARTS=1`) ele aparece, mas **preto**. Em Accurate ele aparece certo.
2. **O 6d3dd9a liga a releitura em todo jogo de Switch 2** e, para isso, tira as macros da thread da frente
   (verificado: `gpu_split.cpp:102-103`; a variável vale para o processo todo). No FE a thread de trás é o
   gargalo. Esse custo **ainda não foi medido**.
3. **Hipótese:** parte das command lists que o Bananza executa é produzida pela GPU, e a versão que chega ao
   parser em Fast é anterior ao produtor. O código tem **três fontes** de palavras para uma entrada
   (verificado, `dma_pusher.cpp:141-163`):
   - **snapshot da submissão** (`submitted_words`), o caso comum;
   - **memória atual sem flush** (`UnsafeRead`), quando a entrada é retomada depois de um acquire
     (`command_resume_offset != 0`) ou não tem snapshot;
   - **memória atual com flush** (`SafeRead`), só com split desligado e DMA Safe (ou Accurate).
   Ler "ao vivo" não quer dizer coerente com a GPU: a segunda fonte pode ler bytes velhos (o host ainda não
   devolveu o que a GPU escreveu) ou novos demais (o jogo já reaproveitou a memória para o frame seguinte,
   que é o motivo do snapshot, `nvhost_gpu.cpp:392-397`).
   A hipótese **não está demonstrada**: falta saber quais palavras o Bananza produz, quem as escreve e que
   versão chega ao parser.
4. **Proposta:** primeiro um build de diagnóstico que compara, por entrada, as palavras usadas com a versão
   coerente e diz o que difere (seção 4.1), e casos dirigidos num harness (4.1.4). Só depois vem o consumidor
   (seção 4.2), sem execução especulativa de comandos; ele só pode ser chamado de exato quando os casos
   dirigidos passarem.

## 1. Restrições

- **Segurança antes de desempenho, com orçamento (diretriz do usuário, 2026-11-05).** Uma pequena regressão
  no FE é aceitável em troca de algo mais seguro e agnóstico, dentro do orçamento de
  `docs/architecture-plan.md`, seção 12.1 (proposta: até 5% de draws/s por item). A praça está em ~20 FPS
  porque a thread de trás trabalha ~43 ms por frame (`docs/back-thread-split-plan.md`, 3.14); o modo 2 do
  split existe para tirar as macros dela, e o custo de cada passo continua medido.
- **No FE, este fork é bem mais rápido que os forks de origem.** O usuário testou o Eglantine e o Lichii:
  no pior ponto da praça, ~14 FPS lá contra ~21 aqui (2026-11-05; versões e configurações não registradas).
  Os forks servem de referência do que o Bananza precisa, não de desenho. Nada deles entra no caminho do FE
  sem A/B aqui.
- Nada ligado por título. O FE é protegido por **classificação correta** (o caminho caro só roda onde a
  GPU produziu os dados), não por aceitar dados possivelmente velhos.
- Toda mudança traz contador no `EDEN_BACK_THREAD_STATS`, variável para desligar e medição de draws/s na
  praça e no palácio com as estatísticas desligadas.

## 2. O que este fork faz hoje (verificado)

| Ponto | Código | Comportamento |
| --- | --- | --- |
| Fonte das palavras de uma entrada | `dma_pusher.cpp:141-163` | Três fontes (seção 0, item 3). Existe ainda a lista de prefetch, executada da cópia própria (`:101-107`). |
| Snapshot | `nvhost_gpu.cpp:392-406` | Só em canais com ABI nativa. Feito porque o jogo reescreve memória de comandos já submetida quando roda à frente da GPU emulada. |
| Parâmetros de macro escritos pela GPU | `dma_pusher.cpp:121-138`, `maxwell_3d.cpp:266` | `IsMemoryDirty` quando os parâmetros começam numa entrada nova; `RefreshParametersImpl` relê com flush. Só na thread de trás. |
| 6d3dd9a | `accuracy_parts.h`, `gpu_split.cpp:102-103` | Releitura em todo título nativo; macros fora da frente. |
| `SafeRead` | `memory_manager.cpp:409-444` | `ReadBlockImpl` chama `FlushRegion`, que baixa **texturas e buffers** da região (`vk_rasterizer.cpp:841-856`). Ou seja, o modo Safe também muda leituras de textura e o tempo. |
| Ordem das esperas de host na frente | `puller.cpp` | Acquires de semáforo drenam (`:151`, `:186`, `:285`). Acquire de syncpoint (`:126-132`) e WFI (`:322-323`) vão para a thread de trás **sem** drenar. O bit de sync da entrada só drena com "Sync Memory Operations" ligado (`dma_pusher.cpp:173-183`). |
| Primeira leitura da CPU de buffer escrito pela GPU | `vk_rasterizer.cpp:883-908`, `gpu.cpp:257-272` | No Vulkan, só registra a leitura (`NoteCpuRead`) e retorna `preemtive = true` para buffers: essa primeira leitura não baixa nada, e as fences seguintes baixam a faixa. É o único "aprendido" que existe hoje, e é para dados lidos pela CPU, não para comandos. |

## 3. O que os forks têm e serve aqui

Os forks são ~14 FPS contra ~21 daqui na praça do FE. O que vem deles é tratado como pista do que precisa
ser verdade para o Bananza, e o desenho é refeito aqui com o custo medido no FE.

### 3.1 Command lists escritas pela GPU (Eglantine e Lichii)

- **Evidência externa (medida por eles, não reproduzida):** e3d8e9c (Lichii #70) conta "about 9k lists a
  second" do Bananza em páginas **escritas por draws**. Isso não prova que as listas inteiras vêm de compute,
  nem qual parte delas difere.
- **O mecanismo deles:** bitmap de páginas que a GPU escreveu (marcado pelo buffer cache, nunca limpo),
  `WaitForWriters` em toda entrada fora do bitmap, e leitura da memória atual (ou de uma cópia feita depois
  do escritor) para entradas no bitmap (8f1435f, 9479d8f, e3d8e9c).
- **Problemas do mecanismo deles para este fork (revisão, conferidos):**
  1. Ler a memória atual para toda página marcada pode trazer palavras **novas demais** (o motivo do
     snapshot daqui). Um bit "a GPU já escreveu esta página" não distingue lista produzida agora pela GPU,
     lista da CPU numa página que a GPU usou antes, outros dados na mesma página ou memória reaproveitada.
  2. `WaitForWriters` em toda entrada multiplica as esperas na thread que limita o FE.
  3. Marcar páginas em cada escrita de storage ou render target acontece **no caminho de draws**.
- **A ideia que fica:** a versão certa de uma entrada é "o snapshot da submissão, com as faixas que
  produtores anteriores ao fetch escreveram". E3d8e9c dá a pista para a ordem: no hardware, o que um draw
  escreve só chega ao fetch de uma lista depois de uma espera de host (acquire de semáforo, acquire de
  syncpoint, WFI, bit de sync), porque o GPFIFO busca à frente. Isso vira o protocolo da seção 4.2
  (**hipótese**, a confirmar com o diagnóstico).

### 3.2 Downloads pendentes com faixas próprias (Lichii 15126fb)

`async_downloads` é um `OverlapRangeSet` compartilhado (verificado, `buffer_cache.h:682-723`), ao lado de
filas de cópias por download (`pending_downloads`). O problema que o Lichii corrigiu está em validar e
aposentar os downloads pelo conjunto compartilhado. Aqui só as faixas lidas pela CPU baixam, o que reduz a
exposição sem eliminá-la. É independente do Bananza: primeiro um teste que reproduza o caso (download mais
novo da mesma faixa antes do pop do antigo), depois o port.

### 3.3 Arrays em vez de mapas em `VisitImageView`/`GetSamplerId` (Eglantine #256)

Os mapas estão confirmados (`texture_cache.h:340-343`, `576-582`). O ganho no FE não segue disso: os bancos
reaproveitados (100adbf) já evitam muitas consultas, e os forks têm o #256 e são mais lentos no FE. Só com
`EDEN_TEXTURE_TABLE_STATS=1` mostrando consultas restantes.

### 3.4 Rede DLSS do FE

Este fork lowera HMMA (verificado: `frontend/ampere/visitor.cpp:484`); isso não prova que toda a rede do FE
roda só por esse caminho. Os forks trocam a avaliação do FE por upscale espacial, FSR 3.1 ou DLSS, por
contrato do FE. Primeiro medir quanto da GPU a rede ocupa (Nsight Graphics ou timestamps em volta dos
dispatches; o `EDEN_GPU_PROFILE` antigo saiu). Se entrar, é um plugin desligado por padrão.

### 3.5 Já cobertos ou fora de escopo

- Lichii #104: este fork já baixa só `cpu_read_ranges` (com escopo: downloads explícitos continuam).
- Lichii #103: o `WriteMemory` daqui não baixa.
- Lote de fences (660e5f0): este fork tem `SignalFenceCoalesced`.
- Tensor e atômicos de append do Bananza: conferir no log ("Global atomic add with no routable storage
  buffer", tela roxa). Os atômicos globais de 64 bits lançam exceção nos emissores citados
  (`emit_spirv_atomic.cpp:473-485`); não vale para todos os atômicos de storage de 64 bits.

### 3.6 Ferramentas

Contadores por caminho de leitura (`EDEN_NX2_CMDPAGE_DIAG` do Lichii) e servidor de depuração com MCP
(Lichii #111) como ideias para depois.

## 4. Plano

### 4.1 Diagnóstico de command lists (antes de mudar qualquer fonte)

**4.1.1 Matriz de testes (usuário, Bananza, sem código novo).** PowerShell novo para cada linha, GPU em
**Fast**, `EDEN_GPU_SPLIT=0` em todas, o resto constante, o mesmo lugar e a mesma câmera:

| | `EDEN_NX2_MACRO_REFRESH=0` | `EDEN_NX2_MACRO_REFRESH=1` |
| --- | --- | --- |
| DMA Accuracy = Default | referência (esperado: chão invisível) | só macros (esperado: chão preto) |
| DMA Accuracy = Safe | listas com flush, sem macro | as duas |

Isso diz se o modo Safe conserta a cor, mas **não confirma a causa**: o Safe passa por `FlushRegion`, que
baixa também texturas e muda o tempo (seção 2). Uma melhora pode vir disso.

**4.1.2 Build de diagnóstico (desligado por padrão, `EDEN_LIST_DIAG=1`).** Observa sem mudar o que é
executado. Para cada entrada em página com faixas modificadas pela GPU, executada pelo snapshot **ou** pela
memória atual (entradas retomadas, `UnsafeRead`):

1. **Versão coerente na posição da entrada:** a frente enfileira um pedido no ring junto com a entrada; a
   thread de trás o grava no fluxo do Vulkan como cópia GPU → buffer privado do diagnóstico, depois de todo
   o trabalho enviado antes da entrada e antes de qualquer coisa enviada depois. Não baixa para a memória do
   jogo nem muda `gpu_modified_ranges`. O resultado é lido de forma assíncrona, frames depois. Isso reduz a
   perturbação, mas não a zera: há barreiras e cópias a mais no fluxo, e o tempo muda.
2. **Comparação:** palavras usadas pelo parser contra a versão coerente. Para cada diferença: deslocamento;
   cabeçalho, dados de método ou parâmetros de macro; método e subcanal; tipo e posição do último produtor
   da faixa; última espera de host antes da entrada (tipo, condição e posição).
3. **Escrita perdida (ponto cego da primeira escrita):** na posição da entrada, a thread de trás confere se
   algum produtor executado **depois** de a frente ter lido a entrada (enviado antes dela, ainda na fila no
   momento da leitura) escreveu nas páginas da entrada. Conta esses casos mesmo quando a página não estava
   marcada na leitura (ideia do `CheckMissedWrite` do Lichii, e3d8e9c).
4. **Pontos cegos que continuam:** produtores fora do buffer cache (imagens, render targets, storage images
   com alias, queries, escritas de HLE). O diagnóstico lista os que conseguir identificar e diz o que não
   cobre.
5. Log limitado (primeiras N entradas, depois amostragem) e contadores por segundo.

No FE, o mesmo build mede: entradas candidatas, marcações por segundo no caminho de draws, consultas por
página e esperas de host que o protocolo da 4.2 acrescentaria. **~0 entradas candidatas elimina quase todo o
custo das transferências; o custo fixo (marcações e consultas) e o das esperas precisa ser medido.**

**4.1.3 O que o diagnóstico pode e não pode concluir.** Diferenças em cabeçalhos ou dados de método,
precedidas por uma espera de host, nas entradas dos draws do terreno, **sustentam** a hipótese nesses casos.
Não demonstram que toda produção relevante passa por uma espera, nem que essas diferenças causam o chão
preto. A causalidade só vem com o consumidor em modo experimental. Escritas perdidas (item 3) sem espera de
host antes derrubam a regra da 4.2, item 2. Sem diferenças fora de macros, a causa está em outro lugar
(bissecção de `EDEN_GPU_HIGH_PARTS` com 14, 2, 4 e 8).

**4.1.4 Casos dirigidos (antes do consumidor).** Um harness fora da árvore, como os do split (ring real,
`DmaPusher` e puller reais, buffer cache e GPU falsos com produtores roteirizados), com a versão esperada de
cada entrada em cada caso:

| Caso | Roteiro | O que precisa sair certo |
| --- | --- | --- |
| Primeira escrita | página nunca marcada; produtor na fila quando a frente lê a entrada consumidora | a entrada vê o produtor (ou o caso é detectado e contado) |
| Produtor de outro canal | produtor no canal A, consumidor no canal B depois de um acquire de syncpoint | a entrada só executa depois de a condição do acquire ser satisfeita |
| Retomada dentro da entrada | acquire no meio da entrada; produtor antes do release | as palavras depois do acquire são a versão coerente |
| Reuso pela CPU | o jogo observa a conclusão (sinalizada antes da hora) e reescreve a memória submetida | a entrada executa a versão da submissão mais o produtor, não a reescrita |
| Dois produtores na mesma faixa | P1 e P2 escrevem a mesma faixa antes do fetch; um deles depois da espera | a versão escolhida é a definida no item 3 da 4.2 |
| Argumentos pequenos em página nova (caso real: Hyrule Warriors, Lichii 9e33027) | compute escreve 4 palavras de argumentos em memória nunca escrita pela GPU; a entrada que as lê vem logo depois | a entrada vê os argumentos sem depender de um limiar de tamanho |
| Escrita parcial de página (caso real: Lichii b13c4c1, #103) | a CPU escreve uma estrutura pequena ao lado de bytes da GPU na mesma página | os bytes da GPU sobrevivem ao upload, sem download síncrono |

### 4.2 Consumidor de command lists (só depois do diagnóstico e dos casos dirigidos; opt-in)

Só pode ser chamado de exato depois dos casos da 4.1.4.

**Versão de uma entrada (definição):** o snapshot da submissão com as faixas escritas por todo produtor
enviado ao ring **antes** da entrada, e só por eles. Produtores enviados entre a espera de host e a entrada
entram (na ordem do fluxo eles vêm antes); no hardware a visibilidade deles sem espera é indefinida, e
esta é uma escolha, documentada. **Revisão 3:** com essa definição, a regra do item 2 abaixo não é exata
(contraexemplo `producer_after_wait_new_page` do harness, seção 11).

**Protocolo:**

1. **Filtro:** bitmap de 1 bit por 4 KiB (2 MiB), marcado pela thread de trás quando executa uma escrita da
   GPU. **Bit desligado não dispensa espera por si só:** só prova que nenhum produtor **já executado**
   escreveu ali.
2. **Dependências, não posições (revisão 2).** "A thread de trás processou o método de espera" não é "a
   dependência foi satisfeita":
   - Acquire de semáforo: já é satisfeito hoje (a frente drena e confere o valor).
   - Acquire de syncpoint: **não é implementado** (`WaitFence` comentado, `puller.cpp:126-132`; só agenda
     `ReleaseFences`). Para servir de dependência, precisa virar uma espera real pela condição
     (syncpoint ≥ valor). **Três coisas que não podem ser confundidas (revisão 3, item 9 da seção 11):**
     1. **O valor observado.** O guest sobe primeiro (`IncrementGuest`, `fence_manager.h:143`) e é o que o
        jogo, o decodificador e as ações do composite veem (`memory_manager.cpp:281-285`,
        `native_video_decoder.cpp:127,603`, `gpu.cpp:332-335`). O host (`IncrementHost`) é o que o evento
        de espera do nvhost usa (`nvhost_ctrl.cpp:152,202`).
     2. **O processamento do produtor pela thread de trás.** A instrução de incremento roda na trás, na
        ordem do fluxo (`puller.cpp:133-138`): quando o incremento é processado, tudo o que veio antes dele
        já foi gravado.
     3. **A conclusão real do trabalho na GPU.** Só aqui o trabalho terminou.
     **Quando o host sobe (verificado):** `IncrementHost` é o callback de `SignalFence`
     (`fence_manager.h:144-145`). Com o comportamento de fence `Default` e o nível Fast, o callback roda **na
     sinalização**, logo depois de `QueueFence` (`:128-130`): o host sobe antes da conclusão. Só com fences
     adiadas (nível High, ou `GPU Fence Behavior` `Balanced` ou `Accurate`, `:113`) o callback espera a
     fence completar (`:123-125`, `:216-239`) e o host sobe na conclusão. **Um acquire satisfeito pelo valor
     do host prova ordem (2), não conclusão (3).** Riscos: incrementos vindos de outros clientes do host1x,
     valores que nunca chegam e custo no FE. Ao estourar o limite de tempo, a dependência continua não
     satisfeita: o canal fica suspenso com diagnóstico (`docs/architecture-plan.md`, 12.2 c); seguir sem ela
     é opção explícita de compatibilidade.
   - WFI: grava um evento no fluxo do Vulkan (`vk_rasterizer.cpp:1125-1145`); serve de marco de ordem, não
     de conclusão.
   - Bit de sync da entrada: drena só com "Sync Memory Operations"; sem isso, é só marco de ordem.
   Com isso, a regra é: na primeira entrada depois de uma dependência nova, a frente espera **a dependência
   ser satisfeita** e a thread de trás passar dela, e só então consulta o bitmap.
3. **Cópia ordenada na posição da entrada:** o pedido de cópia é enviado ao ring junto com a entrada,
   então fica depois de todo produtor enviado antes e antes de qualquer outro. A thread de trás grava a
   cópia (GPU → buffer da entrada, com barreira) nessa posição; a frente lê depois da fence da cópia. Custo:
   uma ida e volta (thread de trás + GPU) por entrada **candidata**. Cópias preservadas na hora do produtor
   (como o 8f1435f do Lichii) são uma otimização posterior, com o mesmo critério de versão.
   **Regra (revisão 3): a transferência tem conclusão própria.** A conclusão é a fence da cópia ordenada
   depois do produtor, e a garantia de que os bytes estão prontos **não pode depender da política de
   callbacks antecipados** (nem do valor do syncpoint, nem do modo de fence). O syncpoint dá a ordem (o
   produtor está antes da cópia no fluxo); a fence da cópia dá a conclusão. Para um **produtor de outro
   canal**, o protocolo precisa **identificar qual trabalho satisfaz a dependência** (a instrução de
   incremento ou o release daquele canal) e garantir que esse trabalho está **antes da cópia no fluxo**;
   esperar a fence da cópia **não resolve uma dependência ausente**, porque a cópia fica na posição da
   entrada, e um produtor depois dessa posição não está nela (`other_channel_missing_dependency`).
   **Política de fence:** mudar as fences globalmente para `Accurate` **não é a solução**: não cria a
   dependência que falta, e muda o custo de todos os jogos. Qualquer mudança de política de fence é
   **medida à parte no FE** (orçamento da seção 12.1 do plano de arquitetura), não decidida aqui.
4. **Publicação:** buffer próprio da entrada, release/acquire. A frente sobrepõe as faixas ao snapshot.
5. **Entradas retomadas** seguem a mesma regra, em vez da memória atual sem flush. Muda um caminho
   existente: atrás da chave, com contador.
6. **Reuso pela CPU (revisão 2: não é necessariamente corrida do jogo).** Em Fast, o emulador sinaliza
   conclusões antes da GPU emulada chegar nelas: `SignalFenceCoalesced` roda o callback na hora
   (`fence_manager.h:80-96`) e o syncpoint que o jogo vê sobe no `IncrementGuest`. O jogo pode então
   reutilizar, legalmente do ponto de vista dele, a memória de uma lista que o emulador ainda vai executar.
   Para faixas candidatas, uma escrita da CPU nessa situação não pode chegar ao buffer do host antes de a
   entrada consumidora ser executada. Duas saídas, a decidir com o caso dirigido "reuso pela CPU": segurar
   essas escritas (o mecanismo de escritas seguradas já existe) até a entrada passar, ou preservar a saída
   do produtor no momento em que ele escreve.

**Regra de visibilidade (revisão 3).** O item 2 decide **quando** a frente pode confiar no filtro. Há duas
implementações, trocáveis num ponto só (`VisibilityRule` em `tools/gpu-contract-harness/contracts.h`):

- **`exact-drain` (regra exata, padrão):** enquanto houver produtor na fila (enviado e ainda não gravado
  pela thread de trás), a entrada espera a thread de trás chegar até ela; só então consulta o filtro. No
  harness passa em todos os casos e escalonamentos (**medido no modelo**, seção 11). É cara no FE só quando há
  produtor na fila no momento do fetch; esse custo ainda **não foi medido** no jogo e entra no orçamento de
  `docs/architecture-plan.md` 12.1.
- **`after-satisfied-dependency` (otimização, desligada por padrão):** espera a dependência nova ser
  satisfeita e a thread de trás passar dela, e depois confia no filtro. Só é exata com uma **garantia
  adicional sobre os produtores**: todo produtor que uma entrada consome passou por uma dependência
  satisfeita **e** não há produtor numa página ainda não marcada entre essa dependência e o fetch. O harness
  tem dois contraexemplos (seção 11): `no_dependency` (nada entre produtor e fetch) e
  `producer_after_wait_new_page` (produtor depois da espera, em página nova, que a definição de versão
  inclui). Só pode ser ligada por escolha explícita, se o diagnóstico (4.1.2, escritas perdidas) e mais
  jogos mostrarem que a garantia vale, e mesmo assim com o verificador por amostragem.

**Riscos:** produtores fora do buffer cache não marcam o bitmap (inventário da seção 7, item 3). Bits nunca
limpos geram falsos positivos; medir contra entradas com bytes realmente diferentes. A espera real do
acquire de syncpoint muda o comportamento de todos os jogos que usam syncpoint, e por isso entra atrás de
chave própria, com A/B no FE.

**Chave e padrão:** `EDEN_GPU_LISTS=0/1`, padrão 0 até passar nos casos dirigidos e no Bananza. Depois
disso, `exact-drain` é a referência correta e o candidato a padrão (`docs/architecture-plan.md` 12.3), mesmo
com um custo pequeno no FE dentro do orçamento (12.1). Acima do orçamento, a pendência é registrada e as
opções de compatibilidade ficam explícitas e opt-in; `submitted` não volta como padrão.
`after-satisfied-dependency` não é candidata a padrão enquanto a garantia acima não estiver demonstrada.

### 4.3 Releitura de macro

Fica como está (`EDEN_NX2_MACRO_REFRESH=0` restaura as macros na frente) até o consumidor da 4.2 provar
que cobre os parâmetros de macro, incluindo parâmetros que atravessam entradas e retomadas depois de
acquire. Depois disso, o 6d3dd9a sai e a releitura volta ao Accurate e ao bit 1. O override de diagnóstico
continua.

### 4.4 Correções pequenas

15126fb (seção 3.2) com teste próprio. #256 (seção 3.3) só com ganho medido.

### 4.5 Medir a rede DLSS do FE

Seção 3.4.

## 5. Ordem e aceite

1. Matriz 4.1.1 (usuário) e, no mesmo build, FE na praça com `EDEN_NX2_MACRO_REFRESH=0` e `=1`.
2. Build de diagnóstico 4.1.2 (código), no Bananza e no FE.
3. Teste e port do 15126fb (independente).
4. Harness com os casos dirigidos da 4.1.4. **Feito no modelo** (`tools/gpu-contract-harness/`, seção 11);
   ainda falta o harness com `DmaPusher` e puller reais.
5. Espera real do acquire de syncpoint, atrás de chave, com A/B no FE.
6. Consumidor 4.2, opt-in. Aceite: casos dirigidos passando; chão certo no Bananza em Fast; no FE, draws/s
   da praça e do palácio ≥ os de antes do 6d3dd9a, e o custo fixo medido (marcações, consultas, esperas).
7. Só então: reverter o 6d3dd9a e decidir o padrão do consumidor.

## 6. O que não fazer

- Ligar correções por título.
- Executar comandos possivelmente velhos como política padrão.
- Ler a memória atual de uma lista sem saber qual versão ela representa.
- Dispensar uma espera porque um bit está desligado, sem antes satisfazer as dependências.
- Tratar "a thread de trás processou o método" como "a dependência foi satisfeita".
- Consultar ou fazer flush dos caches na frente depois de uma espera parcial.
- Portar em bloco dos forks.

## 8. Referências

| Origem | Commit / doc | Assunto |
| --- | --- | --- |
| Lichii | 8f1435f | Listas escritas pela GPU lidas de cópias |
| Lichii | e3d8e9c (#70) | Páginas escritas por draws; esperas de host antes do fetch |
| Lichii | 9479d8f (#54) | Sem `Drain` por entrada; `WaitForWriters` |
| Lichii | 9960298 (#59) | Flush da frente executado na de trás |
| Lichii | 15126fb | Faixas por download pendente |
| Lichii | 0bf0f83 (#104), 3165a2b (#103) | Já cobertos |
| Eglantine | #256 (merge 47882d1) | `bound_ids` em vez de mapas |
| Lichii | `docs/native-dlss-replacement.md`, `docs/FE_UPSCALE_STANDIN.md` | Rede DLSS do FE |
| Lichii | `docs/bananza-*.md` | Diagnósticos do Bananza (ID `040074A01BF12000`) |
| Este fork | 6d3dd9a, c2a5438 | Releitura de macro e `EDEN_GPU_HIGH_PARTS` |

## 9. Revisão 1: o que mudou e por quê

| # | Ponto da revisão | Conferido | Mudança |
| --- | --- | --- | --- |
| 1 | Fast também lê ao vivo (retomada, sem snapshot) | Sim, `dma_pusher.cpp:141-163` | Três fontes na seção 0 e na 2; a hipótese foi reescrita e rebaixada |
| 2 | "Aprendido" não erra só um frame: o parser guarda estado entre entradas | Sim, `dma_pusher.cpp:121-138` e `ProcessCommands` | Opção B removida; protocolo exato na 4.2 |
| 3 | Memória atual pode ser nova demais | Sim, `nvhost_gpu.cpp:392-397` | Versão certa = snapshot + faixas da GPU |
| 4 | Teste não isola a causa; Safe também faz flush de texturas | Sim, `memory_manager.cpp:409-444`, `vk_rasterizer.cpp:841-856` | Matriz 2x2 e build de diagnóstico |
| 5 | Versões e átomos relaxados não formam protocolo | Sim | Bitmap é só filtro; autoridade nos caches; publicação e conclusão explícitas |
| 6 | Espera parcial não autoriza a frente a usar caches | Sim, `memory_manager.cpp:518`, `vk_rasterizer.cpp:862-878` | Toda consulta e flush pela thread de trás, com resultado publicado |
| — | "Primeira leitura velha da CPU" não demonstrado | **Discordo em parte:** no Vulkan, `GetFlushArea` retorna `preemtive = true` para buffers (`vk_rasterizer.cpp:883-908`) e `OnCPURead` não baixa nada nesse caso (`gpu.cpp:257-272`). O `BufferCache::GetFlushArea` citado na revisão é usado pelo OpenGL (`gl_rasterizer.cpp:523`). | Mantido, com escopo: vale para dados lidos pela CPU no Vulkan e **não** justifica nada para comandos |
| — | Texturas: o bit 2 limita a detecção automática, não o download explícito | Sim, `vk_rasterizer.cpp:845-850` | Seção 2 corrigida |
| — | Memória global escolhe a base mais próxima abaixo do endereço | Sim, `spirv_emit_context.cpp:976` | Levado ao plano de arquitetura |

## 10. Revisão 2: o que mudou e por quê

| # | Ponto da revisão | Conferido | Mudança |
| --- | --- | --- | --- |
| — | Primeira leitura da CPU no Vulkan | A revisão aceitou a contestação | Sem mudança |
| 1 | Passar pelo acquire de syncpoint não satisfaz o acquire; WFI só grava um evento | Sim, `puller.cpp:126-132` (`WaitFence` comentado), `vk_rasterizer.cpp:1125-1145`. Além disso, o syncpoint que o jogo vê sobe antes da GPU (`fence_manager.h:142-146`) | 4.2, item 2: dependências satisfeitas; espera real do acquire de syncpoint como passo próprio (5.5) |
| 2 | O fallback "esperar em toda entrada que cai no bitmap" perde a primeira escrita | Sim (contraexemplo correto) | Fallback reescrito: a única opção exata sem a regra é esperar em toda entrada com produtor na fila; só opt-in |
| 3 | `gpu_modified_ranges` não guarda versões; a cópia pode pegar uma versão posterior; reuso pela CPU não é necessariamente corrida do jogo | Sim; o reuso legal vem das conclusões sinalizadas antes da hora (`fence_manager.h:80-96`) | Versão definida pela posição da entrada no ring, com a cópia ordenada ali (item 3); reuso pela CPU como item 6, com duas saídas a decidir |
| 4 | O diagnóstico tem pontos cegos e não pode confirmar o que a 4.1.3 prometia | Sim | Diagnóstico cobre entradas retomadas, conta escritas perdidas e declara o que não cobre; 4.1.3 rebaixada; casos dirigidos (4.1.4) |
| 5 | "~0 entradas filtradas ⇒ grátis no FE" | Sim | Frase trocada pela da revisão |

## 11. Revisão 3: harness dos contratos (T1) e revisão dele

Fonte: `tools/gpu-contract-harness/` (modelo com frente, trás e GPU falsos; `run.sh` com `-O2`, TSan e
ASan+UBSan). Tudo aqui é **medido no modelo**, não no emulador; o que o modelo não cobre está no `README.md`
dele.

| # | Ponto | Conferido | Mudança |
| --- | --- | --- | --- |
| 1 | A regra "produtor visível só depois de dependência satisfeita" é exata? | Não. `no_dependency` e `producer_after_wait_new_page` falham com ela (`WordMismatch`, no aleatório e em todos os forçados menos o `eager`, onde não há janela). O segundo mostra que a regra contradiz a própria definição de versão: um produtor entre a espera e o fetch, em página nova, entra na definição e fica fora do filtro | 4.2: `exact-drain` é a regra exata e o padrão; `after-satisfied-dependency` vira otimização condicionada a uma garantia adicional sobre os produtores, desligada por padrão |
| 2 | Segurar escritas da CPU sobre entradas submetidas e não buscadas | Necessário: `cpu_reuse_no_hold` falha (`WordMismatch`) no aleatório, `gpu-lags` e `eager`, e **passa** em `back-lags` (o upload vem antes do produtor, que escreve por cima). Um escalonamento só não basta para pegar | Pergunta 7.2 respondida no modelo; o mecanismo real precisa ser conferido |
| 3 | Upload das escritas da CPU por palavra (faixas exatas), não por página | Necessário: `partial_page_write_page_upload` falha sempre (`WordMismatch`); o upload da página inteira apaga as palavras da GPU (o caso do Lichii b13c4c1) | Requisito do consumidor e do mecanismo de upload |
| 4 | `valid_until` conferido antes de reaproveitar uma transferência (inclui época do mapeamento) | Necessário: `remap_ignore_valid_until` falha sempre (`WordMismatch`) | Requisito do consumidor |
| 5 | Acquire de syncpoint satisfeito pelo valor do host (`IncrementHost`), não pelo do guest | Necessário: `other_channel_guest_value` falha (`DependencyViolated`) em todos os escalonamentos menos `eager`: a entrada começa antes de a GPU concluir. As palavras ainda saem certas, porque a cópia é ordenada; o que se viola é a dependência | Reforça 4.2, item 2, e o passo 5.5 |
| 6 | Bug do cache (revisão do T1): a validade cobria só as faixas copiadas | Sim. Uma transferência vazia (o filtro não achou nada) ficava válida para sempre, e uma entrada em duas páginas não perdia a validade quando um produtor escrevia na página que o filtro tinha descartado. Com `exact-drain`, `stale_empty_transfer` e `stale_two_pages` falhavam (20/20 no `eager`, 28–37% no aleatório) | `Transfer` separa `requested` (o que foi copiado) de `covered` (a região inteira da entrada no fetch); `valid_until` cobre `covered`, e o contrato lê a validade antes do filtro. Os dois casos passam em todos os escalonamentos |
| 7 | Negativos só diziam "falhou", sem dizer por quê | Sim | Negativos tipados: cada um declara o tipo de falha (`WordMismatch`, `DependencyViolated`...), e qualquer outro tipo reprova o teste |
| 8 | (revisão do T1) Regra por dependências retirada da preferência de padrões; exact-drain como referência; custo não torna exato um caminho potencialmente incorreto | Decisão do usuário e do revisor, sobre o resultado do T1 (`no_dependency`, `producer_after_wait_new_page`) | 4.2 (chave e padrão) e `docs/architecture-plan.md` 12.3 e 13.2 alinhados |
| 9 | (revisão do T1) O valor host do syncpoint não sobe na conclusão da GPU em Fast com fences `Default`: o item 2 da 4.2 dizia que sobe na conclusão (`fence_manager.h:142-146`) e confundia valor observado, processamento pela trás e conclusão | Sim, `fence_manager.h:123-130` (callback na sinalização) e `:113` (adiado só em High, `Balanced` ou `Accurate`). Nos modos adiados o callback espera a fence (`:123-125`) | 4.2, itens 2 e 3: as três coisas separadas; um acquire pelo host prova ordem, não conclusão; a transferência tem conclusão própria (a fence da cópia); produtor de outro canal exige dependência identificada; política de fence medida à parte. Harness: dois modos de incremento do host (`host-early`, `host-deferred`), todos os casos nos dois |
| 10 | O harness não tinha o produtor de outro canal sem dependência nem o syncpoint que chega antes da GPU | Sim. `syncpoint_before_gpu` (passa nos dois modos: a entrada espera a fence da própria cópia), `syncpoint_trusted_as_ready` (negativo: falha com `WordMismatch` em `host-early`, passa em `host-deferred`) e `other_channel_missing_dependency` (falha com `WordMismatch` com as duas regras: esperar a cópia não substitui a dependência) | Requisito do consumidor: não ler bytes por causa de um syncpoint; conclusão pela fence da cópia |
| 11 | O harness não tinha downloads da GPU para a memória do jogo (Lichii 3165a2b e 15126fb) | Sim. `pending_download_vs_cpu_write` passa (escrita nova sobrevive; o upload seguinte leva os bytes novos) em ordens em que o download conclui antes e depois da escrita. Negativos: sem cancelar os pendentes antes da escrita da CPU (`pending_download_no_cancel`, `WordMismatch`); com um conjunto único de faixas pendentes (`pending_download_single_set`, `WordMismatch`) | Requisitos do mecanismo de downloads: cancelar o pendente na escrita da CPU (`ClearDownload`, `buffer_cache.h:209-216`) e um conjunto por download. Fora do modelo: a janela da escrita **segurada** (README do harness) |
| 12 | Janela das escritas seguradas: a CPU escreve numa página com dados da GPU, o aviso fica segurado e o pop assíncrono de um download pendente cai por cima dos bytes novos antes da aplicação | A ausência de proteção é verificada no código (`docs/gpu-contract-inventory.md`, 7.1, itens a a e); a probabilidade não foi medida. O harness reproduz a sequência: `held_write_vs_pending_download` falha com `WordMismatch` em `gpu-lags` e `both-lag` (todas as rodadas), e o positivo `held_write_vs_pending_download_protected` (o pop pula os bytes cobertos por avisos segurados) passa em todos os escalonamentos e nos dois modos de host | Nenhuma mudança de código. Pendência do T4 (seção 12 abaixo) |
| 13 | (revisão do T1) Precisão: em `host-deferred` o consumidor que confia no syncpoint passa porque a política dá uma garantia mais forte; o erro é depender dela sem declará-la | Sim. `syncpoint_trusted_as_ready` passa em `host-deferred` e falha com `WordMismatch` em `host-early` (aleatório, `gpu-lags` e `both-lag`); o texto do README foi corrigido | A regra da 4.2, item 3, fica como está: a conclusão vem da fence da própria cópia, nunca da política de callbacks |

| 14 | Hipótese 7.2 (avisos segurados em blocos de 64 bytes): a aplicação do aviso cobre bytes vizinhos só da GPU? | No modelo, sim: `held_write_block_clobbers_gpu_bytes` (aviso em bloco de 64 bytes; a GPU escreveu o bloco, a CPU escreve uma palavra) falha com `WordMismatch` em todas as rodadas e escalonamentos; o positivo `held_write_block_exact_notices` (avisos exatos) passa. **Problema separado da janela do pop** (linha 12): sem download no roteiro, e corrigir um não resolve o outro | Nenhuma mudança de código. Pendência do T4 (seção 12). No emulador é caminho plausível por leitura (`core/gpu_dirty_memory_manager.h:66-79,94-96,113-121`, `buffer_cache.h:141-157,2105-2128`), **sem ocorrência nem frequência medidas**; o positivo do modelo não decide o mecanismo |

Resultado do último `run.sh` (três builds), na data deste commit: ver `tools/gpu-contract-harness/README.md`,
"Resultado do último `run.sh`": `-O2` com 2000 rodadas aleatórias e 200 forçadas por escalonamento (por caso,
regra e modo de host), TSan e ASan/UBSan com 200 e 20; o LeakSanitizer rodou (confirmado num programa que
vaza de propósito, com as mesmas opções).

## 12. Pendência do T4: escritas seguradas contra downloads pendentes

Só descrição; **nenhuma correção foi proposta no emulador nem será feita antes do T4**. O problema e o grau de
certeza estão em `docs/gpu-contract-inventory.md`, 7.1. Duas direções, cada uma com a declaração da seção 2.2
do plano de arquitetura:

| Declaração | (1) o pop respeita os avisos segurados | (2) as escritas seguradas são aplicadas antes do pop |
| --- | --- | --- |
| Condição nova | O pop (`PopAsyncBuffers`, `buffer_cache.h:703-730`) não grava na memória do jogo os bytes cobertos por um aviso segurado ainda não aplicado | A thread de fences aplica os avisos segurados (o equivalente de `InvalidateGPUCache`) antes de cada pop |
| Esperas novas | Nenhuma esperando outra thread; o pop consulta os avisos (hoje em `GPUDirtyMemoryManager`, atômicos e um `guard`, `core/gpu_dirty_memory_manager.h:26-48`) sem consumi-los, o que o `Gather` atual não permite (ele troca os buffers, `:56-65`) | O pop passa a esperar a aplicação, que toma `buffer_cache.mutex` e consome os avisos de todos os núcleos; a thread de fences ganha uma chamada de `GatherGPUDirtyMemory` (o `static thread_local` de `gpu.cpp:129` já a suporta por thread) |
| Recursos retidos | A faixa fica em `async_downloads` e `gpu_modified_ranges` até o aviso ser aplicado (hoje o pop a tira, `:723-725`): um conjunto de faixas "órfãs" por aviso pendente | Nenhum novo; os avisos já existem |
| Custo sem uso | Uma consulta por faixa de download, sem avisos pendentes; hipótese: desprezível, **a medir** no FE (orçamento da seção 12.1 do plano de arquitetura) | Um `Gather` por fence na thread de fences, mesmo sem escrita segurada: hipótese de custo pequeno, mas toca todos os núcleos; **a medir** |
| Caminhos afetados | `PopAsyncBuffers`; leitura dos avisos pelo dirty manager; o texture cache e as queries também têm pop, e não foram analisados | A thread de fences (`ReleaseThreadFunc`) e a ordem entre `InvalidateGPUCache` e `PopAsyncFlushes`; o `OnCPURead` já faz isso no caminho síncrono (`gpu.cpp:263-268`) |
| Teste | `held_write_vs_pending_download_protected` (já existe) | Roteiro com `ApplyHeld` **antes** de `WaitDownloads` no harness (a acrescentar) |

### 12.1 Dois problemas, separados

| | Janela do pop | Blocos de 64 bytes |
| --- | --- | --- |
| O que é | um download antigo é publicado (pop) sobre bytes que têm um aviso de escrita segurado ainda não aplicado; a aplicação então sobe os bytes velhos | a aplicação de um aviso segurado cobre um bloco de 64 bytes que inclui bytes ainda em `gpu_modified_ranges`; o upload do bloco sobrescreve no host dados vizinhos só da GPU |
| Natureza | **ordem** entre o pop e a aplicação | **granularidade** do aviso (e da subtração em `gpu_modified_ranges`) |
| Harness | `held_write_vs_pending_download` (negativo) e `..._protected` (positivo) | `held_write_block_clobbers_gpu_bytes` (negativo) e `held_write_block_exact_notices` (positivo) |
| Contadores e logs no T3 | próprios (`docs/list-diag-design.md`, 4) | próprios (idem, 5) |

Há uma **terceira intercalação**, lida e não medida pelo diagnóstico: a aplicação do aviso antes do `memcpy` da escrita
(`core/memory.cpp:587-590`, `:649-653`); no modelo, `held_write_apply_before_memcpy` (negativo, sem proteção
modelada). O diagnóstico do T3 vê **avisos registrados**, não escritas concluídas (`docs/list-diag-design.md`, 3.5).

Corrigir um não resolve o outro: a direção (2) (aplicar os avisos antes do pop) não muda o tamanho do bloco que a
aplicação sobe, e avisos exatos não mudam a ordem entre pop e aplicação.

### 12.2 Requisitos registrados para o T4 (revisão do T3)

Nenhuma delas é correção proposta nem decidida; são condições que qualquer das direções da tabela acima precisa
cumprir, para que a escolha não reintroduza uma janela.

1. **"Aplicar os avisos antes do pop" não pode significar rodar uploads e operações do scheduler na thread de
   fences.** A aplicação (`OnCachedWrites`, `vk_rasterizer.cpp:958-992`) toma o `texture_cache.mutex` e o
   `buffer_cache.mutex` **um de cada vez**, em blocos separados (**verificado**), e `CachedWriteMemory` termina em
   `InlineMemoryImplementation`, que sincroniza o buffer e grava no scheduler
   (`SynchronizeBuffer`, `runtime.CopyBuffer`/`ImmediateUpload`, `buffer_cache.h:2110-2127`); a thread de fences
   toma os dois mutexes **juntos** no pop, num `scoped_lock` (`fence_manager.h:286-293`). Esses uploads e
   operações têm **donos** (a thread de trás com o split, a thread da GPU sem ele:
   `docs/gpu-contract-inventory.md`, 1) e uma **ordem de travas** que o T4 precisa levantar por leitura antes de
   propor a direção (2): não a afirmo aqui (**hipótese**: o scheduler como folha). A direção (2) tem de preservar
   os donos e a ordem; por exemplo, a thread de fences só **entrega**
   a tarefa de aplicação ao dono (e o pop espera essa conclusão, ou o pop é adiado), em vez de executá-la. Isso
   precisa de teste de ordem de travas (TSan) no harness, com a espera nova declarada pela seção 2.2.
2. **"O pop respeita avisos pendentes" exige que a proteção esteja publicada antes de os bytes ficarem
   vulneráveis, e que retirá-la não abra outra janela.** Hoje o aviso segurado só é registrado no `Collect`
   (`core/memory.cpp:765`) **antes** de o `memcpy` no guest (`:587-590`, `:649-653`); a direção (1) precisa que
   o registro que o pop consulta esteja visível ao pop pelo menos desde o instante em que o `memcpy` pode
   ocorrer, e que a retirada da proteção (na aplicação) só aconteça depois de o upload ter lido os bytes
   novos. Retirar a proteção cedo reabre a janela (o pop cai entre a retirada e o upload); retirá-la tarde
   mantém a faixa em `async_downloads`/`gpu_modified_ranges` (recurso retido, linha "Recursos retidos" da
   tabela da seção 12). O teste do harness tem de forçar o pop **entre a retirada e o upload**.
3. **Princípio (decisão do usuário): uma intercalação encontrada e reproduzida justifica a correção.** A medição no
   jogo (o build de diagnóstico do T3) serve para **dimensionar** a exposição e o custo, e uma execução sem
   ocorrências **não invalida** a correção: a janela é uma propriedade da ordem permitida pelas travas, não de
   um jogo ou de uma sessão. O que a medição pode mudar é a **escolha entre as direções** e o orçamento de custo
   (seção 12.1 do plano de arquitetura), não a existência do problema. O alcance continua sendo: no harness, as
   duas perdas de dados foram reproduzidas e as proteções modeladas passaram; no emulador, há caminhos
   plausíveis identificados por leitura, sem ocorrência nem frequência medidas; a correção de produção está em
   aberto e o positivo do harness não decide qual mecanismo integrar.

Mudanças de política de fence continuam sendo medidas à parte no FE.


### 13.11 Perguntas ao revisor (uma rodada, [B] e [D])

1. O corte antes da aquisição SafeRead e antes dos métodos da tentativa, com evidência limitada a
   buffers já gravados, é suficiente como primeira ligação A3/A4? Há algum produtor do prefixo,
   sink/draw adiado ou mudança de canal que o desenho ainda trate indevidamente como concluído?
2. Aceita a captura síncrona limitada, diferente de 4.1.2, com submit/oclusão declaradamente
   perturbados? Se isso impede o objetivo diagnóstico, identificar o requisito violado, para o
   fechamento decidir o delta; não liberar substituição por execução da referência.
3. A identidade/guarda restrita de mapeamento e retenção de fonte/staging cobrem remap ABA,
   fila descartada e cancelamento até o teardown, sem inversão de trava? Há mutador ou liberação
   real que escape às entradas citadas e exija ampliar o recorte antes de implementar?
4. A restrição condicional de 7.8 e a ausência de prova de A/M/G/dependência estão suficientemente
   explícitas para que nenhum relatório seja apresentado como versão exata/saúde do guest? Há
   acesso novo que ainda possa ocorrer sob guard de syncpoint ou fora do dono?
5. Os testes propostos alcançam o leitor/payload real (inclusive a indisponibilidade NI sem split),
   conclusão GPU distinta de consumo CPU, progresso sem guest e terminal único, ou sobra um caminho
   em que o harness só confirmaria seu próprio modelo?
6. O orçamento desligado e os tetos ligados são verificáveis sem instrumentação nova por palavra
   ou crescimento ilimitado? Quais dos riscos acima são [B] verificáveis e quais são [D] a conferir
   no fechamento do planejador, conforme AGENTS 2?

**Onde parar:** este rascunho, registro de leitura em `history/validation-log.md` e handoff do codador.
Próxima ação é revisão independente e fechamento pelo planejador; não há código autorizado por esta seção.

### 15.32 Bananza: a etapa 1 original desenha o chão (planejador, 2026-11-15; partidas `221109` e `221854`)

**Build:** `ef6f5b90` com mudanças locais, compilado às 19:53 de 2026-11-14: é a etapa 1 **antes** do delta (bits pelo
alcance inteiro). Não mede o delta. **Medido, uma partida por braço, Bananza no túnel, `base`:** com `cut` o chão de
terra aparece e **sem** os polígonos pretos da releitura de macro (relato do usuário); com `off`, sem chão, como sempre.
`cut`: 20,6 FPS (1% low 3,3), ~10.900 entradas positivas/s depois de entrar no túnel, 99 páginas de lista, escritas da
CPU sobre "palavras da GPU" na hora em que as páginas viram de lista; `off`: 27,4 FPS (1% low 14,3). **Leitura:** o
consumidor resolve o chão (o mecanismo está certo); o custo dessa forma é ~25% no Bananza, além do FE a 7 FPS.
**O que falta saber, com o build do delta (`d8f515e` ou depois):** se o chão continua com os bits só pela marca (se
sumir e o contador de entradas só no alcance subir no túnel, é o limite de CL-B8 agindo: o alcance provado tem de cobrir
o produtor) e quanto das ~10.900 positivas/s sobra; se o custo passar de 3%, o filtro do Fritchii (15.13 passo 9) entra.

### 15.48 Decisão do usuário e o caminho do custo (planejador, 2026-11-15)

**Decisão do usuário (2026-11-15):** "não existe escolha. a folha tem que ser desenhada certo e sem custo". O `cut` só
vira padrão com a folhagem do Ocarina certa **e** o custo dentro do orçamento (3% por item) nos quatro jogos; não há
pergunta de gosto entre folhagem branca e ausente (substitui o último item de 15.47).

**Custo (Bananza, ~10.500 entradas positivas/s, ~28%):** dois caminhos, nesta ordem.
1. **Medida antes do desenho (classe localizada, só estatística):** quantas entradas positivas começam dentro dos dados
   de um método em curso (`dma_state.method_count` diferente de zero no início da entrada) e, delas, quantas são carga de
   macro do 3D ou inline do compute. É o que decide o filtro do Fritchii (15.13 passo 9: só essas são candidatas, e a
   trás confere as outras depois). Se o filtro tirar a maior parte, ele entra; se não, vai direto ao item 2.
2. **Etapa 2, a cópia na hora do produtor** (15.8: o caminho normal da referência, `Nx2ReadListCopy` no Fritchii
   `4f5c531`): a trás copia as páginas de lista logo depois do trabalho que as escreve, e a frente lê a cópia sem
   drenar. Pede os protocolos de CL-B3 e CL-B4 (posição do escritor, canal pendente, staging não coerente); desenho
   próprio, com a referência como base.

**Folhagem branca (Ocarina):** pela regra de defeito visual, primeiro a referência: o Fritchii desenha essa folhagem com
cor? Depois, a primeira divergência num desses draws (captura do Nsight com `cut` na sacada).

### 15.52 O que o planejador do item aproveita de 15.50 e 15.51 (planejador, 2026-11-15; sobre `0bf7363c`)

**Conferido nos logs guardados (`ec3c7e3`, `e2787ab`):** com `off`, zero recusa nativa; com `cut`, além das quatro
recusas gráficas de 15.50 (UP2UR máscara 0x40; `return linkage` em dois programas; `register shadowing`), aparecem
**recusas de compute** que 15.50 não lista: `byte permutation`, `high effective address`, `indexed constant load` e
`return linkage` (33 linhas na partida `065936`). Como o `cut` faz rodar trabalho que antes não rodava, esses computes
podem ser os que geram os dados da folhagem; entram na mesma análise.

**Decisões:**
- **Folhagem: primeiro as recusas, antes de qualquer captura** (15.50 A). Vai ao codador como porte (caminho curto), o
  `UP2UR` geral do Fritchii e a análise das demais recusas, gráficas e de compute, contra a referência.
- **Custo: aceita a divisão de 15.50 B.** A "etapa 2" de 15.48 vira duas: (B1) página sem escrita nova da GPU desde a
  última sincronização não drena (lê a memória), como a referência; (B2) a cópia na hora do produtor, só se o que
  sobrar passar de 3%. Antes do desenho de B1, os contadores (a), (b) e (c) de 15.51 se juntam à medida de 15.48 item 1.
- **Os dois vão num lote** (`docs/inbox/coder.md`): commits independentes, um build; o porte pede revisão do diff, a
  medida é só estatística.
- **S18 D1 à frente na fila do revisor**, logo depois do pedido 48 (risco de imagem errada no FE, defeito no caminho
  comum); D2 e D3 atrás do Ocarina e do Bananza. O dono de S18 é o planejador de shaders; aqui só a fila.

### 15.54 O item (A) do lote foi feito pelo planejador de shaders (2026-11-15; `2de63a61`)

As recusas do Ocarina com `cut` (UP2UR e as demais, gráficas e de compute) estão resolvidas no lowering:
`native-shader-gaps.md` S17.5. A caixa do codador ficou só com o item (B), a medida do custo no Bananza.

### 15.56 FE com `cut`: imagem certa (planejador de desempenho, 2026-11-16)

Usuário, sobre a rodada de `12bc77a3` (`draw-path-plan.md` 25 e 25.1): FE com `cut`, imagem certa e 28 FPS na
captura. Para 15.48 ainda faltam a folhagem do Ocarina e o custo nos quatro jogos. Os `Unmapped Device ReadBlock`
de `172739` não são do `cut`: 3,2 por segundo com `cut` e em `211542` sem (mesmos tamanhos e primeiro endereço).


<!-- moved from docs/gpu-produced-data-plan.md -->

## 7. Perguntas abertas (revisão 2)

1. A regra "produtor só é visível ao fetch depois de uma dependência satisfeita" vale para o NVN? O e3d8e9c
   é pista, não garantia do hardware. O diagnóstico (escritas perdidas) e os casos dirigidos respondem
   parte; o resto depende de mais jogos.
2. Para o reuso pela CPU (4.2, item 6): segurar as escritas da CPU ou preservar a saída do produtor? A
   primeira reaproveita um mecanismo existente; a segunda custa uma cópia por produtor em página candidata.
   **Revisão 3:** no modelo, segurar o upload das escritas sobre entradas submetidas e não buscadas basta
   (`cpu_reuse`), e sem isso o caso falha (`cpu_reuse_no_hold`). Falta conferir o mecanismo real de escritas
   seguradas (junção por página, limites) contra isso.
3. Inventário de produtores: storage buffers de draws e compute, imagens, storage images e render targets
   com alias, queries, escritas de CPU e HLE, cópias, mudanças de mapeamento. Quais podem produzir comandos?
4. O caminho de entradas retomadas (`UnsafeRead`) já causa problemas hoje? O diagnóstico conta.
5. A espera real do acquire de syncpoint é viável sem travar jogos que esperam incrementos de outros
   clientes do host1x (decodificador de vídeo, VIC)?
6. Os forks desenham o chão do Bananza em Fast? Ajuda, mas não confirma.

### 13.1 Recorte e garantia pretendida

A3 e A4 nascem no leitor **que já existe**, não num executor novo: observar o fetch de uma entrada de
GPFIFO, copiar privadamente o estado de buffers na sua posição e comparar com palavras efetivamente
consumidas pelo parser. O backend desta fatia é Vulkan, em canais de ABI nativa, com split 0/1/2. Outros backends/ABIs
registram `unsupported-backend/abi` quando a opção for pedida, sem adaptação fictícia de tick/invalidação.
A execução continua usando a fonte legada; o readback nunca alimenta métodos,
macros nem memória guest. Não se implementa ainda o consumidor corretivo da 4.2, espera de syncpoint,
suspensão persistente de canal, pacote de draw ou transporte para outras threads clientes.

**Opt-in proposto:** token explícito `cmd` em `EDEN_LIST_DIAG=cmd` (combinável com os tokens existentes),
resolvido uma vez por partida. Sem variável nova ou escolha por jogo. Não ativar por `=1` nem pelo antigo
`list`: `list_diag/config.h:21-25,134-152` já reserva `PartList` e inclui esse bit em `=1`, mas o consumidor
não existe. Um bit próprio de diagnóstico evita dar readbacks implicitamente a quem usava esse alias.
O commit de implementação terá de atualizar `env-switches.md` e o anúncio efetivo após o logger existir.
Destino do token: permanecer ferramenta de comparação enquanto a 4.2 estiver aberta; qualquer uso
corretivo será outra política/desenho, com aceite próprio. Nenhum padrão muda neste rascunho.

**Escolha concreta para esta primeira fatia:** uma captura síncrona e limitada por amostra, no dono,
com conclusão própria. Isto **difere** da captura assíncrona frames depois descrita em 4.1.2: propõe
menos estados/lifetime para a primeira ligação real, ao custo de uma espera e um submit por amostra.
A revisão deve aceitar ou contestar explicitamente essa interferência (13.11); a 4.1.2 não é declarada
implementada. Não usar esse ensaio para afirmar equivalência de pacing/oclusão ou correção do terreno.

O que será possível afirmar: "estas palavras usadas pelo parser diferem/igualam estes bytes de um
buffer do host, copiados no corte K, concluídos e invalidados". Só se afirma isso nas faixas com
observação e origem identificadas. **Não** se afirma, com A/M/G e dependências incompletas, que esse
estado é a versão correta de todos os comandos do guest. Igualdade não absolve o legado.

### 13.2 Consumidor real, fontes e ponto de inserção

| Etapa verificada | Fonte / leitura | Consequência para a integração proposta |
| --- | --- | --- |
| Submissão nativa | `nvhost_gpu.cpp:392-408` lê cada entrada com `ReadBlockUnsafe` e preenche `submitted_words`/`submitted_offsets`; `:420-449` intercala listas HLE de espera/incremento | Identificar submissão e entrada; snapshot é baseline privado, não inclui automaticamente escritas posteriores da GPU |
| Ordem de canal | `control/scheduler.cpp:33-53` obtém `shared_ptr<ChannelState>`, agenda BindChannel e chama `Push`/`DispatchCalls`; bind com split é deferido em `:19-30` | O marcador da captura vai depois desse bind e dos métodos anteriores, na mesma sequência SPSC |
| Seleção e retomada | `dma_pusher.cpp:82-110,140-164`: `ResumeNativeAcquire` antes de ler; `submitted` só com offset zero e sem dirtiness que exija SafeRead | Cada retomada é outro corte; não reaproveitar readback anterior ao acquire |
| C1 | `dma_pusher.cpp:146-155`: span de `submitted_words` | Capturar/comparar sem alterar esse vetor nem a condição `submitted` |
| C2 / C3 | `dma_pusher.cpp:156-163`: `GpuGuestMemory` UnsafeRead/SafeRead; `core/guest_memory.h:118-147,160-165` pode devolver span direto ou cópia; SafeRead chama flush | Capturar **antes de construir** o SafeRead, para não confundir seu download/limpeza de tracking com ausência de produtor |
| Parser efetivo | `dma_pusher.cpp:188-243`: cabeçalho em `:210-212`, argumento em `:200-204`, NI em lote em `:191-196`; `dma_word_offset` guarda a posição real | Observar o valor carregado, não uma segunda leitura da memória depois da execução |
| Encaminhamento NI | `dma_pusher.cpp:304-335`; com split, `gpu_split.cpp:285-298` faz a cópia do payload no ring | Para NI no split, a observação usa os bytes da cópia **já feita no ring**, antes de Commit; não relê `base_start` para fabricar evidência |
| Prefetch HLE | `dma_pusher.cpp:101-107`; criação em `nvhost_gpu.cpp:322-357` | Não é comando produzido pela GPU: contar `host-prefetch`, sem captura nem comparação GPU |

Ponto exato proposto: em `Step`, dentro de `header.size > 0`, após calcular o ramo `submitted` e antes
de entrar em qualquer dos três ramos de leitura (`dma_pusher.cpp:146-150`). Manter a emissão anterior
que atualiza `current_dirty` (`:121-138`). A captura cobre a entrada a partir de `command_resume_offset`,
com offset original em palavras; `ProcessCommands` informa quantas palavras realmente consumiu antes
de parar (`:241`). Cabeçalhos/métodos/parâmetros de macro recebem classificação e offset, não só CRC.
Não comparar o sufixo ainda não executado como se tivesse sido consumido. Parâmetro que atravessa
entradas preserva a identidade de cada segmento (`dma_state`, `dma_pusher.h:168-175`). C5/C6 (releitura
interna da macro/FIFO) continuam leitores separados e fora da garantia deste primeiro consumidor.

**Limite importante de C2/C3:** o span pode apontar para guest mutável. Valores escalares são observados
a partir do local já carregado pelo parser; payload NI no split, a partir do payload copiado para o
ring. Sem split, um NI passado por ponteiro a um engine não fornece por si prova de cada valor que
esse engine leu. Quando a fonte não é privada/cópia estável, registrar `observed-value-unavailable`
para esse lote, sem comparação conclusiva. Não introduzir um snapshot extra como fonte de execução,
nem afirmar que um memcpy paralelo do diagnóstico viu os mesmos valores. Esse limite deve aparecer
no resumo do Bananza e nos testes de retomada; a 4.2 não está liberada enquanto persistir.

### 13.3 A4 mínimo, privado deste consumidor

Não criar registro global de recursos, grafo de dependências ou API de tarefas de uso geral. Nomes
abaixo são conceituais; só esses dados precisam existir na primeira implementação.

| Dado mínimo | Campos usados aqui / dono | Para que serve |
| --- | --- | --- |
| Identidade da leitura | sessão, identidade estável do ChannelState, `MemoryManager::GetID()`, ordinal local de submissão, índice da entrada, offset de retomada, número da tentativa | `bind_id` sozinho pode ser reutilizado; GPUVAddr sozinho não identifica memória. `GetID` já existe em `memory_manager.h:54-55`; ChannelState guarda `memory_manager_owner` em `control/channel_state.h:59-67` |
| Corte / versão observada | época do dono (muda no stop/restart do split), posição de transporte local, geração do mapeamento, GPUVAddr/tamanho e segmentos DAddr, baseline de submissão quando houver | Compara posições só dentro da mesma época. O corte é antes dos métodos desta leitura e depois do prefixo anterior, não o número do quadro ou `draw_serial` |
| Evidência de produtor | por faixa observada: posição/canal, tipo de escrita de buffer, footprint conservador, `declarado` ou `gravado`; ausência explícita / overflow de evidência | Identifica quais produtores **gravados** entram antes da cópia. Binding gravável não é prova de shader executado nem de cada byte escrito |
| Evidência de dependência | tipo (nenhuma, semáforo nativo, syncpoint, externa/desconhecida), condição/valor observado, posição da observação e posição do release/produtor **se identificada** | Não substituir por um bool "esperou". Sem origem identificada, a causalidade entre canais é limitada |
| Conclusão da transferência | tick Vulkan da cópia, estado CPU terminal e motivo; tick só acessível ao adaptador do dono | Distingue ring consumido, submit no worker e cópia realmente concluída |
| Validade e resultado | geração/corte de origem, intervalos comparáveis, motivos de cobertura limitada, bytes **próprios**, sucesso/falha/cancelamento | Um resultado é histórico nesse corte; não autoriza voltar a ler o guest ou usar o mesmo handle após remap |

A retenção de canal, memória, fonte e staging é detalhe privado do adaptador, não mais uma abstração
A4 pública. Nenhum tipo futuro de C0/bindless, recurso de draw ou compilador entra aqui.

### 13.4 A3: pedido, dono, ordem e publicação

**Quem pede:** apenas a thread GPU que já executa `DmaPusher::Step` (frente com split; única sem ele).
Serviço de nvdrv só entrega snapshot/metadados da submissão pela fila existente; não consulta cache,
não usa scheduler nem publica diretamente no ring. O ring é SPSC (`gpu_split.h:27-32,93-104`).
Não usar `GPU::RequestSyncOperation` para localizar o corte: ele põe funções numa fila de TickWork
(`gpu.cpp:252-257,277-288`), não na posição do fetch entre os métodos.

Sequência proposta de uma amostra:

1. A frente testa a chave, limite e orçamento, cria o pedido com referências de lifetime e publica
   seus campos imutáveis no transporte existente. Com split, um adaptador **específico de captura de
   command list** insere um `Kind::Call` via a receita de Defer, depois do BindChannel/pré-prefixo e
   antes de emitir métodos da entrada. Publica **imediatamente**, mesmo abaixo de PublishEvery.
   Sem split, chama a mesma receita no dono GPU em linha, sem ring e sem esperar por si própria.
2. O dono verifica sessão/época/canal e executa a consulta do cache. Não há consulta na frente nem
   chamada de rasterizador da frente baseada numa espera parcial. Consultar depois do marcador
   resolve a primeira escrita: um filtro negativo observado antes de consumir o prefixo não pode
   dispensar essa etapa. Não se acrescenta bitmap de páginas nesta fatia.
3. Sob as travas curtas da 13.6, traduz e seleciona os buffers/faixas existentes, fixa a evidência
   do prefixo e retém as fontes. A cópia usa staging privado e o fluxo em ordem (`CopyBuffer` com
   barreira, **sem upload reordenado**). Nenhum FindBuffer que crie/sincronize, nenhum upload do guest.
4. Solta travas de mapeamento/cache; força o submit da cópia, obtém seu tick e espera **só esse tick**,
   com polling finito de `MasterSemaphore::Refresh`/`IsFree` (`vk_master_semaphore.cpp:62-77`,
   `vk_scheduler.h:133-139`). Não usa o `Wait` sem limite de `vk_master_semaphore.cpp:80-109`, nem
   `Finish` como uma operação cancelável que ele não é. Poll no máximo a cada 1 ms, orçamento total
   de 250 ms desde o pedido; stop/cancel observado a cada iteração. O orçamento é de diagnóstico,
   não uma forma de satisfazer acquire. Não esperar trabalho ainda não enviado por outro canal.
5. Só após conclusão: `BufferCacheRuntime::InvalidateStaging` (`vk_buffer_cache.cpp:404-405`) sobre
   o descritor imutável de 7.7 (`vk_staging_buffer_pool.h:25-35,49-58`), copia o mapeamento para um
   vetor CPU próprio, valida a geração novamente e publica o resultado terminal **release**. A
   frente acorda e faz **acquire** antes de ler campos/bytes, depois retoma a fonte legada. No modo
   único, usa a mesma máquina de estados sem espera entre threads. Staging nunca escapa ao parser.
6. O parser registra/compara somente palavras realmente lidas/emitidas (13.2); fecha o relato de
   cada tentativa, com origem, cobertura e interferência. A referência não é sobreposta ao snapshot
   executado. O prefixo anterior a um acquire não é comparado de novo na retomada.

O transporte de Defer já usa publicação e consumo atômicos (`gpu_split.cpp:222-256,374-437`), mas isso
não é publicação dos bytes produzidos pela GPU. O pedido terá slot de resultado próprio, mutex/CV
com predicado terminal + stop, sem sinalização perdida; campos só são lidos após acquire. Só o dono
publica Ready; cancelamento disputa um único estado terminal, impedindo Ready tardio de substituí-lo.

**Progresso sem guest novo:** o pedido bem admitido chama Publish antes de a frente esperar. O dono
não espera outro comando para submeter sua cópia nem um próximo TickWork para publicar resultado.
O worker/Vulkan podem concluí-la com a frente parada. Não registrar ação de syncpoint para acordar
ou executar a captura. O tempo finito termina a amostra com erro, nunca com bytes tratados como prontos.

### 13.5 Capacidade, falha, cancelamento e mudança de dono

Limites propostos, anunciados no startup: uma captura em voo por GPU, entrada de até **64 KiB**,
no máximo uma amostra/s e burst inicial de duas; ledger de evidência até 1024 intervalos por sessão.
Entradas maiores não são truncadas silenciosamente: `skipped-size`. Cabeçalho tem tamanho em palavras
(`dma_pusher.h:77-84`); verificar multiplicação, endereço final e limites antes de alocar. Guardar no
máximo a entrada admitida; logar as primeiras 16 divergências e depois apenas contadores/amostragem.

| Situação | Comportamento proposto, sem alterar o canal guest |
| --- | --- |
| Orçamento esgotado, slot ocupado ou ring cheio | `skipped-budget/busy/queue-full`; continua leitura legada. O adaptador específico só admite Call se couber inclusive Wrap, sem entrar no WaitForSpace do pedido diagnóstico (`gpu_split.cpp:154-174`). Não drenar para conseguir lugar nem executar o pedido na thread errada |
| Canal/AS expirou, sem buffer íntegro, mapa em mudança, remap, fonte não coberta | Resultado explícito `unavailable/stale/limited`, com motivo; não inventa zeros nem considera iguais faixas ausentes |
| Alocação/submit/leitura falhou | `failed`, código/fase e log limitado; desabilita novas capturas na sessão se não puder assegurar recuperação. Erro Vulkan fatal/device lost segue o tratamento existente; o desenho não promete recuperar o dispositivo |
| 250 ms sem conclusão, ou atraso do dono antes de iniciar | `timeout`, desliga as capturas da sessão; não invalida/lê staging pendente. O dono pode concluir descarte depois, sem publicar Ready |
| Cancelado antes de executar Call | terminal `cancelled`; o callback checa antes de usar canal/cache. O registro da sessão mantém o pedido vivo até consumir ou descartar o Call |
| Cancelado durante cópia | acorda a frente com `cancelled`; mantém fontes/staging retidos até o tick ou teardown seguro. Não reutilizar buffer porque o resultado CPU foi cancelado |
| Split para por mudança de configuração | fechar admissões antes de `Drain`/`Stop(false)` (`gpu_split.cpp:83-86,114-151`), cancelar resultado pendente e retirar referências do ring antes de destruí-lo. Incrementar época; próxima leitura usa receita em linha no dono único |
| Split reinicia | época nova, posições/engine do ring zerados por Stop; nenhuma referência/resultado antigo pode satisfazer a tentativa nova, mesmo bind_id/endereço iguais |
| Partida acaba | fechar admissões e cancelar/acordar leitores **antes** do join da GPU (`gpu_thread.cpp:185-189`); preservar contexto até a GPU sair e `split.Stop` unir a trás (`:119`, `gpu_split.cpp:122-151`). Depois limpar Calls descartados. Só então liberar referências CPU de sessão/canal |

O owner loop atual chama Execute sem capturar uma exceção do callback (`gpu_split.cpp:355-358,423`).
A nova receita tem saída terminal em todos os ramos recuperáveis e não deixa exceção de diagnóstico
escapar pelo Call; não altera o tratamento dos métodos do guest. `HasFailedNativeWork` e limpeza de
flags continuam intactos. Também não cria um segundo produtor do ring no shutdown/cancelamento:
essas threads apenas fecham a sessão e sinalizam o slot; o callback/dono faz o acesso ao backend.

Retenção cancelada/timeout não é liberação imediata: o staging é pedido como deferred
(`vk_buffer_cache.cpp:392-393`, `vk_staging_buffer_pool.cpp:112-121`). A fonte recebe uma retenção
privada por identidade da alocação; o DeleteBuffer tem de estacionar uma fonte retida em vez de
liberá-la pelo número de quadros. Hoje só a move para delayed_destruction_ring
(`buffer_cache.h:2380-2387`), insuficiente como prova de tick. Sem ponteiros para slots/vetores.
O dono recolhe retenções quando o tick termina; sem tráfego, podem ficar limitadas a uma amostra
até o teardown, sem prender o leitor. Em encerramento, conservar as alocações até depois de
WaitWorker/Finish no destrutor do rasterizador (`vk_rasterizer.cpp:249-252`) e WaitIdle do renderer
(`renderer_vulkan.cpp:202-205`); não destruí-las antes dessas barreiras. Device lost usa o teardown
fatal existente. O contexto CPU de pedidos pertence à sessão e sobrevive aos joins; a quarentena
Vulkan pertence ao rasterizador e é liberada explicitamente após Finish no corpo de seu destrutor,
com pool/device ainda vivos, não no destrutor tardio de um pedido CPU. Join da thread CPU sozinho
não prova que a GPU largou um recurso. A ordem normal de core fecha serviços/núcleos antes de
`gpu_core.reset` e só depois destrói Host1x (`core/core.cpp:447-463`); não se deduz daí cancelamento
das ações antigas de Composite que capturam Impl. Esta fatia não registra ações novas nem transfere
seu lifetime para tais callbacks; essa restrição de 7.8 permanece na 13.8.

### 13.6 Identidade de memória, remap e travas

`MemoryManager::GetID` identifica o AS, não uma versão do mapeamento. A geração atômica existente
(`memory_manager.h:215`) é incrementada no **início** de Map/MapSparse/Unmap
(`memory_manager.cpp:218-248`); PageTableOp altera estruturas não atômicas (`:133-149`). Ler geração
antes/depois, sem exclusão, não torna seguro um novo walk concorrente nem detecta operação ainda
incompleta. Map de Mapped para Mapped pode trocar DAddr sem notificar a mudança de EntryType
(`:135-149`): não basear identidade só no aviso ao rasterizador.

Proposta restrita ao diagnóstico: uma guarda de leitura/mutação por MemoryManager, instalada desde
a criação desse AS quando a opção estiver ligada. Map/MapSparse/Unmap tomam exclusividade durante
a mutação inteira; a **nova** resolução da captura usa try-lock compartilhado. AS preexistente sem
essa guarda é `unsupported-map-lifetime`, não recebe ativação em tempo de jogo. Não usar o mutex
`contiguous_mutex` como se ele já protegesse as tabelas; não há essa garantia no código.

Ordem obrigatória no adaptador: guarda de mapa → buffer_cache.mutex. Mutadores já chamam invalidação
no rasterizador (`memory_manager.cpp:243-248`; `vk_rasterizer.cpp:1116-1134`); preservar a ordem
existente de textura e buffer, sem segurar o buffer enquanto se pede a guarda de mapa/textura.
Não adquirir scheduling_guard, syncpoint guard, sync_request_mutex ou request_swap_mutex nesse
caminho. Try-lock que não consegue a guarda retorna `map-busy`, sem esperar sob mutex de cache.

A guarda cobre tradução GPUVAddr→segmentos DAddr e gravação/retensão das cópias; soltar antes de
Flush/poll/publicação. Em nova leitura curta da geração, após conclusão, mudança implica `stale-map`:
sem overlay/comparação conclusiva. Remap depois do resultado não muda seus bytes históricos, mas
invalida reutilização; uma retomada resolve de novo. Para C1, guardar também a geração da submissão
sob a mesma guarda ao obter o snapshot; geração diferente no fetch não permite comparar identidades.
Não reter span para a memória guest. A proteção não corrige a semântica geral do remap nem as leituras
legadas: só evita acrescentar um walk inseguro e recusa a prova quando a identidade mudou.

### 13.7 Produtores, versão, conclusão e limites da prova

| Obrigação | Como a fatia a demonstra / onde a evidência termina |
| --- | --- |
| Prefixo correto | Call no mesmo ring depois de BindChannel/métodos anteriores e antes dos métodos desta tentativa; corte/época persistem no pedido. A frente não envia métodos posteriores enquanto espera seu resultado. Sem split vale a mesma ordem de chamada |
| Primeira escrita / página nova | Consulta/evidência feita pelo dono depois de consumir prefixo; nunca decisão negativa de cache na frente. Produtor entre dependência e fetch entra nesse corte, inclusive 4 palavras; nada de limiar ou after-satisfied-dependency |
| Faixa / produtor real | Observação habilitada nos produtores de buffer já existentes: `MarkWrittenBuffer` (`buffer_cache.h:1743-1752`) e cópia/clear (`:269-310`). Registrar canal/posição/tipo; cópia espelha faixas, então só MarkWrittenBuffer não basta. `gpu_modified_ranges` (`:761-775`) é cobertura atual, não histórico de produtores |
| Declarado vs gravado | Storage binding pode ser marcado antes do Configure/retorno do draw: `buffer_cache.h:1243-1244`, `vk_rasterizer.cpp:385-431,783-842`. Observar os mesmos desfechos reais de A2.1, por hook guardado pelo bit `cmd` (independente de BackStats estar ligado), para qualificar evidência; não tratar pipeline rejeitado como produtor executado. Mesmo recorded significa comandos CPU gravados, não sucesso de shader/driver |
| Cópia sem adulterar fonte | Receita como `BlkcmpEnv::FindSingleBuffer`/`CopyParts` (`buffer_cache.h:2201-2229`): consulta pura a buffers existentes sob mutex. Começar só com range contido num buffer registrado; demais casos `unsupported-buffer-layout`. Copiar interseções identificadas, mantendo offsets exatos; nunca FindBuffer/ObtainBuffer/DownloadMemory que criem uploads, escrevam guest ou aposentem tracking |
| Barreira e tick próprio | `vk_buffer_cache.cpp:459-475,562-587`: CopyBuffer em ordem e barreiras; capturar tick retornado por `Scheduler::Flush` (`vk_scheduler.cpp:61-65,387-394`). Acrescentar barreira transfer-write → host-read ao fim da cópia antes desse submit. Tick de consumidor não é callback de SignalFence nem valor guest/host de syncpoint |
| CPU pode ler | Tick concluído, depois invalidação pelo descritor 7.7, depois cópia privada e release/acquire do resultado (13.4). Staging vivo até acabar a leitura; sem coerência assumida da RTX |
| Versão | Para C1: snapshot da submissão **mais a vista dos intervalos de buffers efetivamente capturados no corte**. Só essa vista é comparável; não chamá-la implementação exata de "todos os produtores" da 4.2. C2/C3 usam valores efetivamente observados, com os limites NI da 13.2. Produtor depois do corte não entra, nem se terminar antes de a frente ler o resultado |

Há ainda trabalho anterior retido **na CPU**: `EngineInterface::ConsumeSink` (`engines/engine_interface.h:41-45`)
e draws instanciados adiados (`maxwell_3d.cpp:346-351`, `draw_manager.cpp:96-101`). Consumir o ring não os
materializa por definição. A fatia não chama ConsumeSink/DrawDeferred fora dos pontos existentes para
"melhorar" a referência. Dono detecta sink/draw pendente nos canais do prefixo (identidades limitadas
aos canais vistos na sessão); marca `pending-engine-work`. Isso limita a versão; sem essa evidência
não se pode promover o resultado a exato só porque o tick terminou.

**Dependências entre canais:** acquire nativo só libera a retomada após Matches no valor observado
(`puller.cpp:158-169`), e scheduler mantém/retoma canais pendentes (`control/scheduler.cpp:49-65`,
`gpu_thread.cpp:47-54`). Registrar essa observação e relacionar um release identificado ao prefixo
quando disponível. Syncpoint acquire continua sem espera (`puller.cpp:133-143`); WFI, bit sync ou
valor guest/host antecipado não substituem prova de produtor. Se o produtor/dependência não é
identificável antes do corte, `limited-dependency`; não esperar P futuro que exigiria a frente rodar,
não suspender o canal nem executar comandos futuros para completar uma referência anterior.
O caso de outro canal sem dependência continua negativo mesmo com a cópia concluída.

**A/M/G limitam os dados antes da cópia.** A (pop antigo sobre escrita nova) continua possível em
`buffer_cache.h:714-740`; M registra o aviso antes do memcpy (`core/memory.cpp:650-653,783-784`);
G de 4 B ainda cobre vizinhos em u8/u16/desalinhado (T4, resumo; `core/gpu_dirty_memory_manager.h`,
CollectT). Nem mutex do buffer nem o tick comprovam que o escritor CPU já terminou. Não acrescentar
Gather na frente/fences nem aplicar avisos extras. Se for usado o diagnóstico de avisos existente,
seu silêncio não certifica ausência de M. **Toda referência de buffer nesta fatia leva a ressalva
`AMG-not-proven`**, até haver prova própria do caminho; hazards conhecidos acrescentam os motivos
específicos. Uma igualdade com essa ressalva é observação, não aceite da 4.2.

Também fora da cobertura positiva: imagens/storage images e aliases, queries/semaphores no guest,
DMA lento/inline/reset em CPU, HLE/vídeo/VIC e escrita global não roteável (inventário 3.1). Ledger
cheio, produtor desconhecido e alias não identificado são cobertura desconhecida, nunca "nenhum
produtor". O ledger de intervalos é apenas evidência limitada de escritas de **buffer** observadas,
não oráculo de toda memória. Não marcar por quadro/bitmap para fingir resolver esses pontos cegos.

### 13.8 Restrição do Composite (inventário 7.8)

O adaptador conserva o dono atual: GPUBack com split; GPU sem split; não usa a exceção de handoff
após Drain para criar outro dono. **Citar e preservar 7.8.3–7.8.4:** no Windows, `738c32d`, Bananza
com vídeo e FE tiveram zero off-owner; isso é evidência negativa nessas cenas, não exclusão mútua
nem prova de segurança de toda chamada do renderer. `Tracker` significa última thread em TickWork,
pode mudar em handoff; não é lock nem autorização de acesso.

`RequestComposite` registra ações (`gpu.cpp:415-439`); a ação pode rodar no registrador ou incrementador,
inclusive sob `SyncpointManager::guard` (`host1x/syncpoint_manager.cpp:13-33,76-89`). Composite usa
scheduler/present (`renderer_vulkan.cpp:242-265`). **Nunca** enviar ao ring ou esperar o dono de dentro
desse guard para a captura. Não acrescentar chamadas ao pool/VMA/scheduler em callback, frente,
thread de fences, serviço ou cancelador. Exclusão de allocator/bloco de memória não se obtém só
com um wrapper de encaminhamento nem com buffer_cache.mutex.

Se o aviso de 7.8 aparecer, ou houver evidência de acesso concorrente, desabilitar novas capturas,
qualificar a sessão como `owner-unproven` e retirar conclusões anteriores dessa sessão; manter logs
para investigar contexto/tokens/fences. O conserto do Composite vira desenho próprio antes de
prosseguir com aquela garantia. Esse mecanismo é **detecção**, não prevenção de uma corrida já
ocorrida. A restrição existente não é resolvida por este A3 e não se transforma em executor genérico;
por 7.8.3 não é exigido conserto preventivo de dono sem ocorrência. A revisão deve julgar esse
alcance condicional explicitamente.

### 13.9 Interferência, custo e observabilidade

Com **tudo desligado**, custo proposto novo: uma leitura/teste do bit diagnóstico por fetch/tentativa;
leitura/teste nos pontos de observação de produtor de buffer, nos desfechos de draw/dispatch e nas
mutações de mapeamento. A seleção do loop com posição instrumentada ocorre uma vez ao iniciar o dono,
sem contador/serial nem teste adicional por entrada do ring no loop desligado. Sem ledger,
serial extra por método, cópia, alocação, lock de mapa, tick, wake, submit, readback ou log. O parser
instrumentado só é selecionado depois desse teste (especialização comum da receita, sem teste novo
por palavra no caminho desligado). Verificar código gerado/contadores e medir isso na implementação:
**não** declarar custo zero. O custo sempre ligado de Composite já existe, inclusive RecordOwner
por draw (7.8.4 D3), e não deve ser atribuído de novo a esta fatia.

Ligado: o loop instrumentado anota a posição de cada entrada do ring antes de Execute; no modo único,
a receita instrumentada do pusher anota a posição antes de chamar métodos. Não usar draw_serial para
ordenar DMA/puller/binds. Evidência de produtor e posição só atrás da chave; consulta no dono por amostra admitida;
bytes retidos limitados por 64 KiB + snapshot/relato + fontes retidas, com uma amostra/quarentena.
O ledger para de aceitar evidência ao atingir o teto, sem crescimento sem limite. Medir montagem,
bytes, waits CPU/GPU, latência, amostras elegíveis/admitidas/omitidas, faixas comparáveis e desconhecidas,
diferenças por classe de palavra e fonte; log por sessão mostra opção, limites e commit.

**Interferência explícita:** um submit por captura, barreiras/copias e espera do tick alteram timing e
submissões. `Scheduler::SubmitExecution` chama `EndPendingOperations`, que zera ZPassPixelCount64
(`vk_scheduler.cpp:387-389,469-471`): 7.5 continua aberto. Registrar a contagem de submits extras e
`occlusion-queries-perturbed` em toda sessão deste ensaio. Um resultado visual diferente com `cmd`
não demonstra causa nem autoriza patch de query/precisão. Não mudar globalmente a política de fence,
Safe DMA, releitura de macro ou sincronização de host para fazer o diagnóstico parecer funcionar.

### 13.10 Verificação proposta e portões para implementar

Não acrescentar apenas um modelo de fila que imita a implementação. Estender o harness de contratos
com a receita extraída **usada no caminho de produção** e o adaptador do ring real; integrar
`DmaPusher`/puller reais com backend/memória falsos conforme 4.1.4. Testar parser e interrupção/reentrada,
não só o classificador puro. Resolver dependências de build sem substituir o consumidor por outro
parser falso. A revisão do desenho precede qualquer extração/código.

| Caso dirigido proposto | Resultado exigido / mutação que deve derrubá-lo |
| --- | --- |
| Snapshot A, produtor P1 ainda na fila em página nunca marcada, fetch E; incluir 4 palavras e cruzar 4 KiB | owner vê P1 antes de decidir cobertura; tirar o marcador/deferir depois de E ou filtrar negativo na frente falha |
| P1 → dependência → P2 em página nova → E → P3 na mesma faixa | captura inclui P1/P2 gravados e exclui P3; mover CopyParts para depois do resultado ou usar regra só pós-dependência falha |
| Offset zero e retomada após acquire, método/NI/macro atravessando entradas | novo corte no sufixo, sem recontar prefixo e sem usar bytes antigos; reaproveitar resultado da primeira tentativa ou zerar offset falha |
| C1, SafeRead, UnsafeRead; prefetch HLE e entrada vazia | fonte legada intacta, HLE/vazia não capturam; trocar fonte pela referência, capturar depois do SafeRead ou tratar prefetch como memória GPU falha |
| NI com span guest mutável, com e sem split | evidência usa payload efetivamente copiado no ring; sem observação real marca indisponível; segunda leitura usada como prova ou "igual" para NI não observado falha |
| Outro canal: release identificado antes de E; acquire não satisfeito e produtor independente capaz de avançar; syncpoint só com callback antecipado | não forja dependência, preserva scheduler nativo; tratar host/guest value ou Drain como cópia pronta falha; remover limitação de dependência deve falhar o negativo |
| Worker consumiu Call mas tick ainda não concluiu; memória não coerente com cache CPU velho | sem Ready/leitura antes do tick e da invalidação; remover wait, trocar tick ou retirar invalidate derruba asserção de sequência/bytes |
| Publicação/resultado sob threads reais | nenhum campo parcial, notificação perdida ou terminal duplo; publicar Ready antes de bytes, retirar predicado/ordem release-acquire ou permitir Ready após Cancelled falha. Não depender só de TSan detectar weak memory |
| Fila cheia incluindo Wrap; pedido pequeno abaixo de PublishEvery; zero guest novo depois | queue-full contado sem acesso na frente; pedido admitido sempre acorda o dono e termina; retirar Publish, chamar Reserve bloqueante ou fazer fallback no front falha |
| Produtor declarado com pipeline rejeitado; sink/draw CPU ainda pendente | não recebe status de produtor executado/versão exata; promover binding a execução ou omitir pending-engine-work falha |
| A, M (pausa entre aviso e memcpy), G u8/u16/desalinhado, aliases e produtor não coberto | ressalvas/intervalos desconhecidos preservados, nunca "exato" por igualdade; remover AMG-not-proven ou converter ausência/overflow de ledger em nenhum produtor falha |
| Remap/unmap antes de executar, durante gravação e após tick; ABA do mesmo endereço; AS diferente com mesmo bind_id | walk protegido, geração/identidade diferentes recusadas; usar só GPUVAddr, tirar guarda/checagem de geração ou validar só EntryType falha |
| Cancelar antes do Call e depois de gravar, timeout com GPU parada | leitor termina sem bytes, tick ainda retém fonte/staging; liberar retenção na chegada de Cancelled/timeout ou ler staging para fabricar erro falha |
| Stop(false), restart e fim de partida, com Call nunca executado e com cópia em voo | uma conclusão terminal, nenhum UAF/reuso de época, teardown sem depender de guest; remover cancel/wake, reciclar fonte antes do tick ou aceitar resposta da sessão anterior falha |
| Composite fora do dono ou sem dono; captura pedida a partir de callback de syncpoint | captura recusada/contexto contaminado, sem enqueue/espera sob guard; ignorar contaminação ou permitir segundo produtor do ring falha |
| Tudo desligado e limites excedidos | mesma saída/ordem legada, zero ações diagnósticas, omitidos explícitos; habilitar capture no alias =1 ou ignorar teto/tamanho/overflow falha |

Executar O2, TSan (trabalho entre threads), ASan+UBSan e ordens aleatórias relevantes na implementação;
relatar **casos de cada execução**. Cada teste novo deve cair com sua mutação compilada e restaurada;
executor comum recusa sinal, exceção, seleção vazia e falha de build como prova. Os 29 casos do modelo
existente são regressão útil, não liberação por si da ligação real. Harnesses adicionais conforme os
arquivos compartilhados efetivamente alterados (FrameStats/staging, diagnóstico, executor comum).

**Windows após desenho fechado/implementação:** MSVC dos arquivos reais (pusher, gpu_thread/split,
MemoryManager, buffer_cache templates e vk_*); testes dirigidos no alvo real; Bananza em uma cena
**que tenha leituras de command list comprovadas pelos contadores**, incluindo retomada se ocorrer.
Rodadas desligado/ligado com mesmo save/câmera/configuração, logs `-Pack` com commit/.info e contadores
de cobertura, dependência, first-write, espera, remap, queries perturbadas e Composite. Cena sem
amostra comparável é **cobertura ausente**, não sucesso; vídeo apenas não substitui command list.
Chão/cor podem orientar investigação, mas este ensaio não declara causalidade nem corrige a imagem.
Não exigir os três jogos por hábito: FE serve para triagem de custo **desligado** no caminho quente,
na próxima rodada conjunta apropriada; Bananza mede interferência/cobertura opt-in. A/B com método e
ruído de AGENTS 7 se o custo decidir aceite. Ramo não coerente exige teste sintético/placa apropriada,
não se considera exercitado só porque a RTX informa memória coerente. Parada/carregar outra partida
e alternância split 0/1/2 precisam de validação de lifecycle com o mesmo build.

### 13.13 Desenho fechado A3/A4 (planejador, 2026-11-08, árvore `b744534`)

O desenho a implementar é **13.1–13.10 com as decisões abaixo**, que prevalecem sobre o texto do rascunho onde
divergirem. Rodada única concluída (13.12); B1 incorporado escolhendo uma das saídas que o próprio revisor ofereceu
(marcar a rota como indisponível), sem hook novo, então não há delta a revisar antes de codar. Classe contrato.

**B1, rotas de NI (conferido por leitura, `dma_pusher.cpp:305-332`, `maxwell_3d.cpp:925-937,955-972,1014`,
`kepler_compute.cpp:454-480`):** a observação de carga efetiva só é afirmada onde há **um único consumidor** dos bytes
de NI e ele é a cópia para o ring:
- **Observada:** split ativo, entrada que `DmaPusher` manda direto a `split.MultiMethod` (sem `FrontMacros`, ou motor
  sem `FrontRunsMacros`); a observação é a cópia já feita no ring, antes do `Commit` (13.12, resposta 5).
- **Indisponível, com motivo próprio (`front-consumed`):** qualquer entrada que passe por `FrontCallMultiMethod` de
  Maxwell3D ou KeplerCompute, inclusive o caminho não-macro do Maxwell (a frente lê o span para estado/shadow antes da
  cópia do ring; com C2/C3 mutável as duas leituras não são provadas iguais). Parâmetros de macro acumulados em
  `fs.parameters` e consumidos pela frente entram aqui. Nenhuma releitura do guest como prova; nenhuma inferência a
  partir das escritas emitidas pela macro.
- **Sem split:** como no rascunho (indisponível para NI).
- O resumo agregado conta as entradas por motivo; uma captura com qualquer `front-consumed` nunca é relatada como
  igualdade completa.
- Testes: a rota real `FrontRunsMacros`/`FrontCallMultiMethod` (Maxwell e Kepler, macro que termina no lote e
  parâmetros que atravessam entradas) produz `front-consumed`; o caminho direto produz observação; mutação que marque
  a rota da frente como observada, ou que atribua ao consumidor os bytes da segunda leitura, derruba por asserção.
  Rotas futuras (observar na leitura da frente) ficam fora desta fatia.

**[D] incorporados como requisitos (13.12):**
1. Corte e prefixo como no rascunho; não adquirir `scheduling_guard` no callback; não consumir `ConsumeSink` nem
   `DrawDeferred` para completar a referência; binding/`MarkWrittenBuffer` não é prova de execução.
2. Captura síncrona aceita como ensaio histórico opt-in: esperar o tick devolvido por `Flush`, invalidar e copiar; a
   perturbação do submit extra (inclui o `ResetCounter` de 7.5) é declarada no relatório; nada de causalidade visual.
3. Guarda de mapeamento no `MemoryManager` (não no fd/view); ordem mapa → cache, try-lock e soltura antes de
   submit/poll; invalidação por remap também entre `Ready` e a comparação do parser (resultado limitado/stale, não
   diferença conclusiva); retenção por alocação, não por `BufferId`; quarentena conta no teto até depois do terminal
   CPU, inclusive em stop/restart do split; conferir GC, join, destruição e falha de submit.
4. Restrição do `Composite` (7.8) como está, sem registro, enqueue nem espera sob o guard de syncpoint; a contaminação
   invalida o resumo da sessão inteira, inclusive `Ready` anteriores, com revogação identificável nos logs; as
   condições limitantes (`AMG-not-proven`, cobertura, `pending-engine-work`, `limited-dependency`) vão também no
   resumo agregado; release com origem conhecida separado de valor só observado.
5. Testes acrescentados: remap depois de `Ready` e durante `ProcessCommands`; cancelamento entre preencher os bytes e
   publicar o terminal; falha depois de gravar a cópia e antes do tick; fonte removida por JoinOverlap/GC com a cópia
   cancelada em voo; o fake de conclusão sem timeline não depende só de `Refresh` (o WaitThread também atualiza).
6. Custo e tetos: auditar o custo desligado do pin/retirada em `DeleteBuffer` e da coleta de quarentena (nada de
   lookup/refcount/alocação sempre ligados); declarar à parte bytes pinados (64 KiB limita a cópia, não a fonte) e
   metadados por canal com teto/overflow explícitos (canais não são removidos, `gpu.cpp:118-150`); os 250 ms limitam
   espera e publicação do pedido inteiro, de forma cooperativa e declarada (sem prometer preempção de mutex ou
   chamada Vulkan); teste separa timeout CPU de término/liberação GPU.

**Validação:** como 13.10 (harness com receita, pusher/puller e transporte reais; Windows com Bananza numa cena com
command list, custo desligado e interferência opt-in separados), mais os casos de B1 acima.

**O que derrubaria:** uma rota de NI que escape às três categorias acima; um mutador de tabela fora de
Map/MapSparse/Unmap; uma liberação de fonte que a retenção por alocação não cubra.

### 13.15 Fechamento do delta de 13.14 (planejador, 2026-11-08, árvore `af037de`)

**Conferido:** a rota existe como descrita (`dma_pusher.cpp:191-196,304-306`; `puller.cpp:470-488`): métodos abaixo de
`non_puller_methods` (0x40) em NI são consumidos palavra a palavra por `CallPullerMethod` na frente, com split ativo ou
não, sem cópia do payload para o ring.

**Decisão (substitui a lista de categorias de 13.13 por uma regra de lista positiva):**
- **Observada** continua sendo só a rota provada de 13.13: entrada NI enviada por `DmaPusher` direto a
  `split.MultiMethod`, com um único consumidor, observada na cópia do ring antes do `Commit`.
- **Toda outra rota é indisponível**, com motivo: `front-consumed` (renomeado para cobrir qualquer consumo na frente:
  `FrontCallMultiMethod` de Maxwell3D/KeplerCompute **e** os métodos do puller abaixo de 0x40 via
  `Puller::CallMultiMethod`/`CallPullerMethod`), `no-split` (split desligado) e `unclassified` (qualquer rota que o
  código venha a ter e que não seja a observada). Indisponível nunca vira igualdade completa no resumo.
- Com isso, achar outra rota fora da observada **não é mais gatilho de parada**: ela cai em `unclassified` (ou no motivo
  existente que a descreve), é contada e o codador a registra na entrega. Continua gatilho só uma rota que pareça
  **observada** sem estar provada (por exemplo, um segundo consumidor dos bytes do ring).
- Testes acrescentados: NI do puller (por exemplo `SemaphoreSequencePayload` com dois argumentos em ABI nativa, split
  ativo) produz `front-consumed`; mutação que trate método < 0x40 como observado derruba por asserção.

É a mesma saída que o revisor aceitou em 13.12 (marcar indisponível), aplicada como regra geral; não há mecanismo,
dono ou thread novo, então não volta ao revisor antes de codar. O resto de 13.13 vale como está.

### 13.19 Entrega do delta B1/B2 de 13.18 (codador, 2026-11-08)

Base do delta `6c0af7f` (K1 já entregue separadamente); produção B2 `b1b304d`, testes/harness B1+B2
`83b4aad`. Só o delta da revisão 13.18: nenhum mecanismo novo de captura, fonte C1/C2/C3 ou propriedade
de coerência geral foi introduzido. A revisão independente do delta e os gates Windows continuam pendentes.

**B1, verificado por execução.** O harness agora extrai **inteiros e sem reescrever** os corpos de
`FrontCallMethod`, `FrontCallMultiMethod`, `FrontRunMacro` e `FrontRunsMacros` de Maxwell3D e KeplerCompute.
O interpretador Turing é o cabeçalho de produção. Os casos novos usam uma macro que emite os três parâmetros:
dois chegam na primeira entrada; a segunda, sem outro header, termina o lote. Antes do consumidor real da
frente, depois da classificação diagnóstica, um hook muda o span vivo de 31 para 41. Ambos os runners reais
emitem **17,23,41**, limpam o FIFO e só executam após o último parâmetro. O diagnóstico conserva 1 header
comparável, 3 parâmetros indisponíveis, 0 diferenças e 3 unknown, sem promover leitura histórica a execução.

Colaboradores simulados, explicitamente fora da prova: inicialização/armazenamento do FrontState, layout de
registradores, posições/armazenamento das macros, sink das escritas de hardware, uploads, DMA e draw deferido.
O layout Regs sintético só permite compilar os ramos completos; não se afirma validação desses ramos de hardware.
Upload/FIFO DMA inesperado falha explicitamente. O caminho JIT e a seleção do macro engine por native_context
não foram exercitados. Os corpos que acumulam/consomem parâmetros **não** foram substituídos por fake.
Assim os casos exigidos couberam no Linux; não se adiou B1 para um jogo nem para um teste Windows não executado.
Detalhe do limite em `tools/command-list-harness/README.md`.

**B2, verificado por execução.** `Request::Terminal` verifica o prazo sob o mesmo mutex que protege a disputa
Pending→terminal. Ready vencido vira Timeout, com motivo e sem bytes. Cancelamento/timeout que já venceu mantém
a precedência. O caso novo chama Capture **em linha**, expira dentro de Read e só chama Wait depois de Capture
retornar: não há waiter que possa corrigir a publicação pelo proprietário. Confere estado, bytes vazios, motivo,
recusa da nova tentativa e liberação pelo caminho GPU concluído, sem quarentena indevida. O prazo continua
cooperativo; não preempta mutex nem API Vulkan. Não se alterou o tratamento de trabalho GPU incompleto.

**Harness executado, saída 0:** `sh tools/command-list-harness/run.sh`, O2, TSan e ASan+UBSan,
ordem lexicográfica e sementes 11/12 em cada build. **Cada uma das nove rodadas pareadas**:
- receita: **19 casos / 237 asserções**;
- integração (DmaPusher/ring/Puller e os corpos de macro reais): **12 casos / 98 asserções**.
Nenhum relatório de sanitizer. ASan com `ASAN_OPTIONS=detect_leaks=0`: **vazamento não validado**.
Python invocado com `python3 -I`, inclusive pelo run.sh e pelas extrações por mutante.
Catch2 oficial 3.7.1 / Boost 1.83 / fmt 10.1.1 extraídos em /tmp, como em O1.3; biblioteca Catch2 O2 sem sanitizer.
A primeira compilação da expansão recusou um alias ausente de DrawManager no fake (0 casos daquela tentativa);
corrigido o colaborador e rodada inteira repetida. O aviso de dram não usado é do ramo interpretador extraído,
pois ARCHITECTURE_x86_64/JIT não está habilitado neste harness; não foi ocultado nem contado como falha de teste.

**Limite de compilação.** Linux compilou os TUs reais `dma_pusher.cpp`/`gpu_split.cpp` e os extratos completos
citados, além da receita. Não compilou os TUs inteiros de Maxwell/Kepler/Puller, o adaptador
`renderer_vulkan/vk_rasterizer.cpp`, `video_core/gpu.cpp`, `vk_*`, os templates de buffer_cache ou o emulador MSVC
(AGENTS 6). Compilação Windows e `tests.exe "[cmd-diag]"` continuam necessários; o jogo/log de A3/A4 continua
como gate anterior, sem alegar uma medição nova ou validação Vulkan aqui. Produção de macros não foi alterada.

**Mutantes, rodada completa com saída 0:** `python3 -I tools/command-list-harness/mutants.py`;
10/10 controles do executor comum; baseline **0/31**; **35/35** aplicados, compilados e derrubados,
com **31 casos isolados por mutante** (1085 execuções), **52 combinações** de falha normal
de CHECK/REQUIRE. Crash, exceção, falha de ferramenta e seleção vazia não contam. Mutações em cópias;
fontes e binários de controle não reaproveitam uma compilação falha.

| Mutação | Casos que derrubaram (cada caso isolado) |
| --- | --- |
| `maxwell-early-run` | 1: cmd real Maxwell front macro ends in a batch across entries with a changing span |
| `kepler-early-run` | 1: cmd real Kepler front macro ends in a batch across entries with a changing span |
| `maxwell-drop-continuation` | 1: cmd real Maxwell front macro ends in a batch across entries with a changing span |
| `kepler-drop-continuation` | 1: cmd real Kepler front macro ends in a batch across entries with a changing span |
| `compute-front-as-observed` | 2: cmd real parser excludes front macro dispatch and no split; cmd real Kepler front macro ends in a batch across entries with a changing span |
| `ready-after-deadline` | 1: cmd inline capture rejects Ready expiring during final byte preparation |
| `no-copy` | 1: cmd real recipe waits invalidates and owns bytes |
| `wrong-tick` | 4: cmd real Step preserves C1 and both guest sources across a page; cmd real acquire resumes with new cut only on suffix; cmd real owner loop sees first queued writer before fetch and excludes future writer; cmd real recipe waits invalidates and owns bytes |
| `no-completion` | 3: cmd real recipe waits invalidates and owns bytes; cmd timeout terminal does not release incomplete GPU resources; cmd deadline releases reader while GPU stays pinned |
| `no-invalidate` | 1: cmd real recipe waits invalidates and owns bytes |
| `no-map-validation` | 2: cmd real recipe waits invalidates and owns bytes; cmd remap rejects reference after tick |
| `ready-after-cancel` | 4: cmd timeout terminal does not release incomplete GPU resources; cmd cancellation between bytes and publication wins; cmd cancellation before call avoids backend; cmd inline capture rejects Ready expiring during final byte preparation |
| `free-incomplete` | 2: cmd timeout terminal does not release incomplete GPU resources; cmd deadline releases reader while GPU stays pinned |
| `stale-unprepared-final` | 2: cmd callback allocation failure is terminal and preserves legacy execution; cmd NI missing evidence is never equality |
| `stale-unprepared-word` | 1: cmd callback allocation failure is terminal and preserves legacy execution |
| `capture-disabled` | 1: cmd disabled real Step performs no capture actions |
| `no-word-generation` | 1: cmd resume compares only consumed suffix and validates map per word |
| `no-slot-limit` | 2: cmd timeout terminal does not release incomplete GPU resources; cmd bounded budgets and ledger include pending quarantine |
| `no-size-limit` | 1: cmd bounded budgets and ledger include pending quarantine |
| `no-ledger-limit` | 1: cmd bounded budgets and ledger include pending quarantine |
| `no-contamination` | 1: cmd session revokes historical observations |
| `cross-owner-origin` | 1: cmd release origin is scoped to address space and owner epoch |
| `no-normal-retirement` | 1: cmd pinned allocation survives cache deletion and slot reuse until GPU release |
| `no-allocation-pin` | 1: cmd pinned allocation survives cache deletion and slot reuse until GPU release |
| `no-AMG-qualification` | 1: cmd report qualifies reference and aggregates classes and sources |
| `promote-rejected-prefix` | 1: cmd declared buffers from rejected work never inherit a later recorded outcome |
| `reset-detail-budget` | 1: cmd report qualifies reference and aggregates classes and sources |
| `no-unknown-count` | 3: cmd real Maxwell front macro ends in a batch across entries with a changing span; cmd real Kepler front macro ends in a batch across entries with a changing span; cmd NI missing evidence is never equality |
| `no-class-count` | 1: cmd report qualifies reference and aggregates classes and sources |
| `implicit-alias-cmd` | 1: cmd explicit token is independent of aliases |
| `puller-as-observed` | 1: cmd real puller NI is front consumed even with active split |
| `front-as-observed` | 2: cmd real parser excludes front macro dispatch and no split; cmd real Maxwell front macro ends in a batch across entries with a changing span |
| `no-ring-observation` | 1: cmd real direct NI observes only the existing ring copy |
| `no-immediate-publish` | 2: cmd real ring publishes tiny Call immediately and checks wrap capacity; cmd real owner loop sees first queued writer before fetch and excludes future writer |
| `no-suffix-resume` | 1: cmd real acquire resumes with new cut only on suffix |

### 13.20 Revisão do delta B1/B2 de 13.18 (revisor, 2026-11-08, árvore `cd25fdd`)

**Veredito: delta aprovado por leitura; B1 e B2 de 13.18 encerrados, sem [B] novo.** Recorte:
`b1b304d`/`83b4aad` e relato 13.19. Não reabre o restante de A3/A4 nem libera o conserto geral da 4.2.
**Todos os bloqueantes desta parte: nenhum remanescente no delta.** Referências relativas à raiz.

- **[D] B1 atendido no recorte exigido.** `extract.py:37-57` passa a extrair os corpos completos de
  FrontCallMethod/FrontCallMultiMethod/FrontRunMacro e a seleção FrontRunsMacros dos dois engines, sem trocar a
  acumulação ou o runner por stubs. A macro usa o interpretador Turing de produção. Os dois casos integrados
  começam com 17/23 em uma entrada, terminam sem novo header em outra, mudam 31 para 41 no Front chamado pelo
  consumidor real depois da classificação e exigem emissão 17/23/41, FIFO vazio, nenhum disparo prematuro,
  um header comparável e três parâmetros indisponíveis/unknown
  (`tools/command-list-harness/integration.cpp:249-290`; `fakes/video_core/engines/maxwell_3d.h:35-46`;
  `kepler_compute.h:21-26`). Conferidos contra DmaPusher e os corpos Maxwell/Kepler reais. Isso cobre o que
  faltava em 13.18; armazenamento, layout sintético, sinks, DMA/uploads, seleção native_context e JIT continuam
  limites explícitos, não prova do hardware ou das engines inteiras. As mutações de execução precoce,
  continuação perdida e promoção a observado atingem os corpos/classificação corretos; a extração por mutante
  lê o overlay antes da fonte original e o build usa esse extrato (`mutants.py:18-25,60-77`).
- **[D] B2 atendido sem mudar a aposentadoria GPU.** `Request::Terminal` confere Pending e o prazo sob o mesmo
  mutex; Ready vencido torna-se Timeout com bytes vazios e motivo, e um terminal anterior conserva precedência
  (`src/video_core/list_diag/cmd.h:85-99`). O caso da receita Capture expira dentro de Read e só chama Wait
  depois do retorno, cobrindo a execução em linha sem depender de outro waiter; confere liberação concluída,
  ausência de pin/quarentena e recusa de Ready posterior (`src/tests/video_core/command_list_diag.cpp:200-218`).
  O guard tem mutação própria. Complete/poll, cancelamento e recursos incompletos não foram alterados. O prazo
  continua cooperativo; a checagem não preempta Vulkan, cópia ou mutex. O chamador ainda desabilita a sessão
  vencida depois do callback/Wait (`src/video_core/dma_pusher.cpp:205-210`).
- **[D] Evidência e gates preservados.** Relato coerente por leitura: 19 + 12 = 31 casos, seis entradas novas
  somadas às 29 anteriores = 35 mutantes; 35 × 31 = 1085 execuções isoladas relatadas. Não reproduzi os
  19/237, 12/98, controles 10/10 ou 52 combinações de kills. LSan desligado não valida vazamentos. Mantidas
  as deixas de 13.18 sobre época do ledger, alcance de cpu-wait-us e custo desligado: build MSVC/Vulkan e
  tests.exe, A/B FE com cmd desligado contra `489357f` e Bananza opt-in para cobertura/interferência são gates
  distintos. Não inferir custo zero nem execução Vulkan dos fakes.

**Verificação:** só leitura do delta/relato, receita e consumidores/parser/executor adjacentes. As suspeitas
originais de B1/B2 foram conferidas nos caminhos corrigidos, sem surgir razão para sondagem profunda.
Nenhum build, harness, sonda, mutante, sanitizer, MSVC, Vulkan, jogo, A/B ou consulta externa executado.
Diff check documental limpo. Retorno só por delta novo ou evidência dos gates, conforme AGENTS 2.

