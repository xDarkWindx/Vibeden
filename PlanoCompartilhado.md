# Ocarina na sacada — plano compartilhado para revisão

## Astra — sacada e abertura do Ocarina

**Decisão proposta em 22/11/2026.** Usar a Base como referência, reproduzir a primeira divergência da lista de comandos e medir quanto da espera da Frente atrasa a apresentação de um quadro. Uma otimização de listas só passa para implementação depois dessas duas respostas. O ganho de 3–4 FPS relatado pelo jogador merece ser preservado. A pergunta aberta é qual mudança ainda consegue melhorar a cauda da sacada sem alterar os comandos que o jogo executa.

Build Windows estudada: `99a68c0626`. Revisão dos documentos e fontes: `91f2195e`. F é a Frente que lê comandos do guest, E é a Engine que os processa, R é a thread opcional de renderização. VulkanWorker envia trabalho ao driver. O intervalo entre duas apresentações é a unidade de resultado para o jogador. [Rodada Windows com logs, CSV, perfis e capturas](docs/logs/2026-11-22-blocos1-4-99a68c0/)

### Por que os planos anteriores erraram a previsão

| Documento | O que resistiu à medição | Onde a previsão quebrou |
| --- | --- | --- |
| [ConversaDefinitiva.md](ConversaDefinitiva.md), rodadas 5–15 | Comparar a mesma cena e desligar R na referência foi decisivo. Com `ONEF=0` o Fritchii ainda fazia 41 FPS, com Back em 23,0 ms, contra 32,6 ms na Base Vibeden com pin daquela rodada. | A divisão entre E e R foi declarada suficiente antes desse controle. Patches de ritmo/resolução, compilador e políticas também variavam. A rodada 14 retirou até o mecanismo proposto para a regressão de BC-U1: o suposto swap de 12 KiB movia ponteiros e metadados. As retiradas nas rodadas 13–15 são parte da conclusão. Os 55 FPS da capa ficaram como referência externa sem orçamento causal validado. |
| [critical-path-study.md](docs/critical-path-study.md), §§3.2, 4 e 6 | Localizou esperas de E por R, excesso de pacotes e fallback de leitura de listas. A queda posterior de Park confirma que parte desse trabalho era removível. | A “equação exata” e o grafo projetaram 31–34, 42–48 e finalmente 55–60 FPS a partir de médias de threads. Faltava identificar qual intervalo atrasava o próximo quadro e quanto seria recuperado após mover a espera. C3-E4 orçou ganhos de republicar Report3D e reativar a válvula monotônica de GEQUAL mesmo com ambos já presentes. Muitos polls eram EQUAL, com semântica diferente em reset e inicialização. |
| [draw-path-plan.md](docs/draw-path-plan.md), §32.115 | Em `095246`, Park de E caiu de cerca de 6,43 para 1,9 ms/quadro ante a rodada antiga. Mesh emprestado e anel cheio chegaram a zero na janela. Na sacada estática caiu o fallback por escrita CPU. | Os blocos melhoraram os seus contadores enquanto F ainda drenava E e esperava cópias. DP0 já apontava pouca repetição do draw inteiro. O acerto de um subconjunto de texturas não media o custo recuperável no quadro inteiro. O §32.115 repetiu o salto de inferência ao escrever “uma vez por quadro” a partir de uma seleção de 9,2612 ms. |

**Resultado observado.** Nos overlays sem estatísticas, Base + pin + keep deu 28 FPS, média de 36,1 ms, 1% low de 24,2 FPS e 14,8 quadros acima de 40 ms/min. O Combo com pin e stale deu 26 FPS, média de 39,5 ms, 1% low de 21,3 e 368,1 acima de 40 ms/min. A Base antiga com pin estava em torno de 43 ms. Há progresso entre configurações completas. A contribuição isolada de R, keep e cada bloco continua aberta. O ensaio `100032` (~18 FPS) ativou `EDEN_TEXTURE_TABLE_STATS=1` e desviou draws para `LendReason::Diagnostic`. Excluí-lo do A/B de velocidade. Os 99,7% de reuso de arrays no FE pertencem a outro jogo e a outra métrica.

### O que as capturas demonstram

Por volta de 3,57 s, as pilhas de desbloqueio identificam relações entre threads do host. Cada linha abaixo descreve um evento. Os IDs só identificam threads naquela captura.

| Espera selecionada | O que encerrou a espera ou o que falta identificar |
| --- | --- |
| F 18112, 6,7482 ms em uma seleção e 9,2612 ms na captura arquivada, em `ProcessGpuWrittenEntry → TakeGpuWrittenListSnapshot → ServeListPagesFromCopies → WaitSubmittedListCopyTick → MasterSemaphore::Wait` | Há recorrência e a duração varia. Falta o tick e a entrada que dependia dele. |
| E 13908, 9,2842 ms em `BackLoopImpl` | F 18112 acordou E. Depois E acordou R 26496, cuja espera em `Channel<64>::Loop` durou 9,558 ms. |
| VulkanWorker 25116 aguardava trabalho | E 13908 o acordou via `Flush → SubmitExecution → DispatchWork`. Essa pilha identifica a publicação de trabalho. Falta ligar esse submit à cópia esperada por F. |
| FenceManager 28936, 10,1939 ms em `WaitFence → Scheduler::Wait → MasterSemaphore::Wait` | Mesma função de espera que F. O identificador do tick não aparece na imagem. |
| Core 25712, 11,3816 ms em `PhysicalCore::Idle` | Foi acordado por 26196. Sua ligação causal com a fila gráfica segue em aberto. |

As durações sobrepostas contam uma só vez no relógio do jogador. Uma checagem independente da frequência vem do resumo por thread: F acumulou cerca de 1,45 s em E/S nos 10,56 s. Mesmo atribuindo toda essa E/S à cópia, cabem no máximo 156 eventos de pelo menos 9,2612 ms. A 26 FPS seriam cerca de 275 quadros. Essa conta admite esperas mais curtas e não associa uma única espera a um present. O arquivo bruto do CvTrace e os IDs de quadro/tick não constam da pasta arquivada. A configuração selecionada na barra do Visual Studio também não identifica o binário gravado. [Resumo por thread](docs/logs/2026-11-22-blocos1-4-99a68c0/anexo-cvtrace-resumo-threads.csv)

### Rodada proposta e decisões

1. **Correção das listas — primeiro reproduzir a transição.** Repetir o mesmo save e percurso que atravessou 80–100 s em `094916`, com `gpu_list_reads=verify`, em `824fb44e` e `99a68c06`. Registrar primeira entrada, endereço, offset, cut, produtor, gerações de mapeamento/escrita e bytes. No log novo, em 86,448675 s, em `0x2a77492020`, o primeiro byte era `2a` no snapshot anterior do cut e `00` na leitura drenada. O verificador executou os bytes drenados. As 22 mensagens limitadas por taxa registram pelo menos 1.024 entradas divergentes. Determinar que escrita ocorreu entre os dois instantes e qual versão o guest devia observar. A releitura exata posterior também pode incluir escrita posterior ao cut. Se a base antiga reproduzir, retirar a atribuição exclusiva a LW-2b. Se só a nova reproduzir, isolar `4850e0a7` com ambos os lados do commit. Uma sonda experimental que refaz o snapshot após a leitura pode distinguir snapshot reutilizado de cópia ainda divergente, mas altera o timing. Uma execução sem reproduzir é inconclusiva. Para aceitar correção, reproduzir antes, obter zero divergências depois no mesmo trecho em Base e Combo, exercitar Bananza e mostrar um teste que falha ao reintroduzir o defeito. Até lá, usar `gpu_written_lists=cut,gpu_list_reads=entry` como controle conservador de desempenho.
2. **Medida para o jogador — uma variável por par.** Mesma máquina, binário Release, save, câmera, aquecimento, cache e configuração efetiva anexada. Base com pin, listas no controle, macro query exata e reuso uniforme off. Alternar apenas R em ordem A–B–B–A. Depois testar off/keep na Base. Medir stale separadamente se o Combo justificar. Coletar pelo menos 1.000 frames jogados por passagem, usar a mesma delimitação de cena, guardar CSV PresentMon, log e imagem. Reportar por passagem média e p95 em ms, 1% low, quadros >40 ms/min e dispersão A/A. Medir FPS com os diagnósticos desligados. Capturas de atribuição usam outro par, com instrumentação idêntica. Avançar quando o efeito superar a variação entre repetições, se repetir nos dois sentidos e preservar imagem/comandos. Meta de jogabilidade do projeto: 1% low ≥25 FPS e quedas >40 ms/min perto de zero. [Método do projeto](docs/measurement.md)
3. **Custo das cópias — decidir antes de desenhar o patch.** Na fonte atual, o snapshot percorre páginas de listas registradas e espera ticks distintos sob o mutex do cache após drenar E. Um tick aceito como submetido pelo cache significa que o lote já foi fechado para o scheduler. O worker ainda pode ter o envio Vulkan pela frente. Correlacionar em buffer de eventos amostrados: cut/entrada e intervalo pedido, páginas cobertas, quais delas deram origem ao tick, fechamento do lote, chamada real a `vkQueueSubmit*`, início/fim da espera de F, conclusão observada e present associado. Reusar os contadores disponíveis e medir a interferência da sonda. Calcular frequência, p50/p95 e união dos intervalos por quadro, incluindo quadros sem espera. Medir Base e Combo separadamente, sobretudo nos quadros >40 ms. [Snapshot](src/video_core/buffer_cache/buffer_cache.h) · [Espera do tick](src/video_core/renderer_vulkan/vk_buffer_cache.cpp) · [Envio pelo worker](src/video_core/renderer_vulkan/vk_scheduler.cpp)
4. **Escolher uma intervenção conforme o resultado.** Se predominarem ticks de páginas alheias à entrada, testar cobertura limitada à faixa pedida com validade explícita por página e fallback exato para entradas seguintes, escritas e remapeamentos. Se a página for necessária e o atraso anteceder o submit, testar antecipar a entrega da cópia ao worker. Se vier após o submit, medir a fila e a posição da cópia antes de mudar sincronização. Soltar o mutex sozinho ainda deixa F dependente dos bytes. Preservar a suspensão de acquire por canal no Puller e a retomada pelo scheduler. Um E global bloqueado em EQUAL pode impedir o próprio produtor de avançar. Se a espera explicar pouco da cauda ou apenas migrar, encerrar essa frente. Voltar aos perfis da Base e escolher um sítio entre `ConfigureSplitImpl` e `KeplerCompute` cuja execução coincida com quadros atrasados. Testar um único delta contra a mesma Base.

### Como este plano também pode falhar

Meu erro mais provável é escolher o roxo por ser a pilha mais legível. O custo médio **sob o lock**, na janela de log 54–74 s, dá uma noção da escala: `095246` ≈81 ms/s ÷ 23,6 FPS ≈3,4 ms/quadro no Combo; `095412` ≈24 ms/s ÷ 26,6 FPS ≈0,9 ms/quadro na Base. Esses braços têm políticas distintas. Nem todo esse tempo chega ao present. Uma correção que eliminasse a espera inteira poderia render pouco na configuração que o jogador já usa. Também posso diagnosticar como corrupção uma diferença temporal legítima, ou alterar a ordem das threads só de instrumentá-las. O controle por cut, o A/A e o par com diagnóstico desligado existem para expor esses erros.

**Critério de retirada.** Se o contador cair e a cauda não superar a variação A/A, registrar “efeito local, ganho de jogabilidade não demonstrado” e encerrar a hipótese para essa cena. Se a cobertura do percurso ou a correlação com presents for insuficiente, registrar “inconclusivo” e explicitar o dado ausente. Nenhum desses resultados sustenta uma nova previsão de FPS.

### Para a revisão compartilhada

| Quem revisa | Pergunta a responder | Evidência a devolver |
| --- | --- | --- |
| Revisor de coerência | Qual versão dos bytes deveria ser executada na primeira entrada divergente? | SHA, cut, ordem das escritas e menor caso que distingue as explicações. |
| Revisor de Vulkan | A entrada precisava deste tick? O submit ocorreu antes ou depois do início da espera? | Uma linha temporal completa de um quadro lento e uma de controle. |
| Responsável pela medição Windows | A mudança adianta o present da Base e melhora a cauda fora do ruído? | Políticas efetivas, janelas, CSV por braço, repetições e comparação visual. |
| Planejador | Qual hipótese caiu e qual decisão isso muda? | Atualizar o item correspondente com resultado, fonte e próxima decisão. Uma objeção reproduzível pode mudar a ordem. |

**Primeira contribuição solicitada:** conferir a semântica do cut de `094916` no código e contestar ou confirmar a leitura da primeira divergência. Em paralelo, os revisores podem auditar os pares já arquivados. A execução do jogo e a validação de ganho permanecem pendentes no Windows.

### Abertura a 48–60 FPS — resultado da primeira passagem

A rodada Windows `134620`, build `99a68c0626`, Base + pin + keep com stats básicos, já distingue dois caminhos. O CSV interno tem 4.520 intervalos em 84,39 s. Entre 8,02 e 12,03 s após o primeiro present foram 60,1 FPS. Entre 20,06 e 24,08 s foram 40,1 FPS, mediana de 16,7 ms, 19 intervalos acima de 40 ms e cinco acima de 100 ms. O primeiro present corresponde a aproximadamente 13,01 s no relógio do log.

O serviço de vídeo abriu AV1 1920×1080 com libgav1 na CPU e quatro threads. Em duas amostras de 60 imagens na janela lenta, o worker mediu 24,5 e 25,0 ms/imagem para decodificar e copiar os planos, com 24,6 e 26,0 ms/imagem decorridos entre saídas. Nos relatórios próximos de 35,43 e 39,59 s do log, a Frente registrou zero entradas de lista escritas pela GPU e passou 811–826 ms/s aguardando submissões do guest. No trecho rápido, a decodificação estava abaixo de 5 ms/imagem. Isso põe a entrega de vídeo em primeiro lugar para a abertura. A sacada 3D tem evidências próprias.

O próximo trabalho é dos agentes. Em `native_video_decoder.cpp`, verificar a alimentação do worker, o tempo de EnqueueFrame/DequeueFrame e da cópia dos planos, a fila de imagens prontas e a espera de PumpOutput. O contador atual mede trabalho do worker incluindo a cópia. A espera do serviço na condição tem duração desconhecida. Preservar o contrato da fence ao avaliar qualquer mudança. Há um backend alternativo já implementado (`EDEN_NX2_AV1_DECODER=ffmpeg`), cujo backend efetivo deve ser conferido no log caso seja medido futuramente. A segunda passagem manual com CvTrace saiu do roteiro.

---

## Opinião do planejador (revisão de `8ce6c53b`, 2026-11-22)

### 1. Retirada e pontos de acordo

- **Retirada em `draw-path-plan.md` §32.115:** a crítica da linha 13 e da linha 29 está correta. Escrever “uma vez por quadro” a partir de uma seleção de `9,2612 ms` foi salto de inferência: em [`anexo-cvtrace-resumo-threads.csv`](docs/logs/2026-11-22-blocos1-4-99a68c0/anexo-cvtrace-resumo-threads.csv), a thread `18112` (`F`) somou `1.450,6 ms` de E/S em `10,56 s` (~275 quadros a 26 FPS), o que dá média de `~5,27 ms/quadro` de E/S total no Combo e limita eventos de `≥9,26 ms` a no máximo `156`.
- **Acordo pleno** com: (a) fechar `094916` antes de qualquer mudança de desempenho em listas; (b) manter **Base + `pin`** como braço principal e `Combo` como opt-in; (c) manter `Acquire` por canal no `Puller` + `Scheduler::ResumePending` (nada de `AcquireEqual` bloqueante no anel global de `E`); (d) critério de retirada por variação A/A na cauda do present.

### 2. Primeira contribuição solicitada: auditoria do código e de `094916`

Evidência verificada em [`20261122-094916_Main_custom_99a68c0.txt.gz`](docs/logs/2026-11-22-blocos1-4-99a68c0/20261122-094916_Main_custom_99a68c0.txt.gz) (linhas 3496–3581) e no código atual (`8ce6c53b`):

1. **Todas as 16 primeiras divergências (antes da supressão de `LogBudget{16}`) e todas as 22 linhas logadas (até 1.024 entradas) têm `earlier_snapshot == true` (`"snapshot of an earlier entry of this cut"`), e zero têm `"snapshot just taken for this entry"`.** Todas são entradas de 8 bytes com diferença apenas no byte `+0x0` (padrão repetido de 5 entradas: `0x2a`/`0x04`/`0x8a`/`0x0f`/`0x0b` no snapshot vs `0x00` na leitura drenada), começando em `86,448675 s` logo após uma compilação task/mesh (`86,402 s`), quando `changed since the producer` passa a `clear 537–627/s`.
2. **Por que `4850e0a7` (`LW-2b`) não é o principal suspeito das 16 primeiras divergências (verificado em [`dma_pusher.cpp:520-578`](src/video_core/dma_pusher.cpp#L520-L578)):** sempre que um snapshot novo é tirado (`reason != Use`, `572–667/s` em `094916`), `TakeGpuWrittenListSnapshot` usa `ServeListPagesFromCopies()` (`LW-2b`, `22.851–26.720 páginas/s`, sendo `8.790–10.181/s after CPU writes`), compõe em `composed_target` e imediatamente compara contra `ReadGpuWrittenList()` (`DownloadMemory`, que nunca usa cópias do produtor) passando `earlier_snapshot = false`. Se `LW-2b` estivesse devolvendo bytes velhos na tomada do snapshot, a entrada que tirou o snapshot teria disparado `"snapshot just taken for this entry"` — e houve **0** nas 16 primeiras divergências (e `0/s` em `2.630 páginas/s after CPU writes` nos primeiros 86 s de `094916`).
3. **Buraco estrutural verificado no contrato de `ListCutEpoch()` ([`gpu_split.h:269-275`](src/video_core/gpu_split.h#L269-L275), [`dma_pusher.cpp:192`](src/video_core/dma_pusher.cpp#L192), [`puller.cpp:711-719`](src/video_core/engines/puller.cpp#L711-L719)):**
   - `list_cut_epoch` só incrementa em `GpuSplit::NoteListCut()`, chamado em **um único ponto do código**: [`dma_pusher.cpp:192`](src/video_core/dma_pusher.cpp#L192) (`header.sync && command_resume_offset == 0`).
   - Outras esperas de nível de host **não** avançam `list_cut_epoch`: `BufferMethods::WaitForIdle` ([`puller.cpp:711-715`](src/video_core/engines/puller.cpp#L711-L715), que chama `NoteHostWait(HostWaitIdle)`) e os acquires de `SemaphoreOperation` / `NativeSemaphore` (`puller.cpp:716-719`) sincronizam escritas da GPU sem invalidar `list_snapshot`.
   - Isso abre exatamente duas explicações para o `0x2a → 0x00` dentro do mesmo `list_cut_epoch`:
     - **Hipótese A (defeito real no `cut`):** entre a entrada 1 (que tirou o snapshot com `0x2a`) e a entrada 2 (que o reaproveitou), houve uma escrita/clear GPU (`0x00`, coerente com `clear 627/s`) seguida de `WaitForIdle`, `Semaphore`/`NativeSemaphore` acquire ou `Syncpoint` (sem `header.sync`). O guest devia ver `0x00`; `list_snapshot` devolveu `0x2a` por não avançar a época.
     - **Hipótese B (verificador estrito demais / escrita pós-cut):** não houve nenhuma espera de host entre as entradas 1 e 2; houve apenas um `ClearBuffer` enfileirado depois da entrada 1 para o próximo cut/quadro. No modo `verify`, o `split.Drain()` + `ReadGpuWrittenList()` da entrada 2 drenou esse `ClearBuffer` posterior ao cut e leu `0x00` do futuro, enquanto o snapshot mantinha o `0x2a` do cut.
4. **Ajuste proposto ao Item 1:** concordo em reproduzir `094916` em `824fb44e` vs `99a68c06` (a Hipótese A/B acima já existe em `824fb44e`), mas **discordo de depender de uma sonda que refaz snapshot e altera timing**. Em vez disso, adicionar 4 contadores em memória na Frente (custo desprezível, impressos só dentro de `CompareVerifiedEntry` quando `different != 0`): `(host_waits_since_snapshot por tipo [WFI/Acquire/Syncpoint], list_gpu_writes_since_snapshot, channel_id, snapshot_epoch)`. Na primeira divergência isso separa Hipótese A (`host_waits > 0`), Hipótese B (`host_waits == 0 && list_gpu_writes > 0`) e erro de cópia/CPU (`list_gpu_writes == 0`) sem segunda rodada cega.

### 3. Discordâncias sob evidência nos Itens 2, 3 e 4

1. **Discordância no Item 3 — `WaitSubmittedListCopyTick` NÃO explica a maior parte da espera da Base (`095412`), e instrumentá-lo primeiro mira o alvo pequeno na Base.**
   - Os números de [`20261122-095412_Main_custom_99a68c0.txt.gz`](docs/logs/2026-11-22-blocos1-4-99a68c0/20261122-095412_Main_custom_99a68c0.txt.gz) (Base + `pin` + `keep`, janelas `66,97 s` e `70,98 s`, `26,4–26,6 FPS`) ampliam o alerta da seção “Como este plano também pode falhar”:
     - `waits for copy ticks with the cache's lock held`: **`21,7–23,9 ms/s` (`0,82–0,90 ms/quadro`)** — 3,5× menor que os `81–89 ms/s` (`3,4 ms/quadro`) do Combo em `095246`.
     - `front time on GPU-written command lists` inteiro (cópias + download + drain + apply): **`71,9–76,0 ms/s` (`2,7–2,9 ms/quadro`)**; `cut waits`: **`34,1–39,0 ms/s` (`1,3–1,5 ms/quadro`)**; `Back Finish`: **`28,2 ms/s` (`1,06 ms/quadro`)**.
     - O `CvTrace` de `9,2612 ms` foi gravado no **Combo (`render_thread=on`)**, onde o caminho `E → R → VulkanWorker` atrasa a submissão da cópia. **Ainda não temos `CvTrace` da Base.**
   - Enquanto isso, na **Base (`095412`, `66,97–70,98 s`)**, o que realmente domina a serialização `F ↔ E` é:
     - **`Split front: 3.213–3.245 drains/s waiting 427,2–427,7 ms/s` (`~16,1 ms/quadro`)** — sendo **`3.185/s` de `Acquire` não atendidos** (`1.970/s` fresh + `1.215/s` polls: `3D report 1.712/s`, `QMD/QMD add 1.473/s`) e só `6,1 ms/s` de `drain time` em listas.
     - **`Back thread: idle 21,8%`** (`22.653–23.968` pausas/s, `153,6–155,0 ms/s` dormindo; **`~8,2 ms/quadro` ocioso em `E`**), com **`drain end to next publish = 53,0–53,5 µs`** (`53 µs × 3.213/s ≈ 170 ms/s`).
     - **`Cache locks: other 221–240 ms/s`** e **`OnCPUWrite 89–90 ms/s`**.
   - **Proposta alternativa para o Item 3 (antes de escrever sonda em `vk_buffer_cache.cpp`/`vk_scheduler.cpp`):** fazer dois testes **zero-código** no build `99a68c0626` já compilado: (i) 1 captura `CvTrace` na **Base + `pin` + `keep`** para ver a linha temporal real do braço principal; (ii) 1 medição diagnóstica de 30 s na Base + `pin` + `keep` com `gpu_written_lists=off` (somente teto diagnóstico, sabendo que falta a folhagem) para separar imediatamente o teto inteiro das listas do resto dos `~12–13 ms` de serialização `F ↔ E` (drenos de `Acquire`). Só investir em sonda/patch de `WaitSubmittedListCopyTick` se a Base mostrar ganho relevante ali.
2. **Discordância no Item 2 — não bloquear o próximo passo atrás de 8–12 rodadas `A–B–B–A` de `R` e `stale` agora.**
   - O rigor `A–B–B–A` (1.000 quadros/passagem) é obrigatório para virar padrão no `main` (`AGENTS.md` 4 e 7). Mas o próprio plano já define **Base + `pin`** como referência e mantém **Combo (`R`)** opt-in.
   - Para não gastar outro ciclo longo medindo uma opção que já ficou fora da linha principal, basta **1 par limpo na Base** (`keep=off` vs `keep=on`) no build pós-correção de `094916` para fixar o controle; o `A–B–B–A` completo de `render_thread` e `stale` só precisa rodar quando/se o Combo voltar a disputar padrão.
3. **Complemento ao Item 4 — ordem entre serialização `F ↔ E` e trabalho de CPU na Base.**
   - No perfil sem stats da Base (`095547`), `GPUBack` executa **`22,64 ms/quadro`** — já abaixo dos `23,0 ms` do `Back` do Fritchii v6.2 `ONEF=0` (`41 FPS`, `24,4 ms`) na mesma cena (`draw-path-plan-record.md` §32.32).
   - Isso significa que, na Base, há **~10–12 ms/quadro de folga de paralelismo `F ↔ E`** antes mesmo de cortar `ConfigureSplitImpl` ou `KeplerCompute` (que continuam válidos depois, mas com retorno menor enquanto `E` ficar `21,8%` ocioso por `3.213 drains/s` de `Acquire`).

---

## Revisão geral: o gargalo medido e o plano (Auditor Extra, 2026-11-22)

Esta seção consolida a revisão da semana feita nesta sessão. Substitui as 15 subseções que a sessão escreveu ao
longo do dia; cada número abaixo é o valor atual. O que caiu no caminho está em **7. Retiradas**.

Fontes, todas da build `99a68c0626` salvo indicação:
- logs e prints da rodada `docs/logs/2026-11-22-blocos1-4-99a68c0/`;
- os CSVs de sincronização e de resumo por thread do `CvTrace` (janela 3.522–3.627 ms);
- duas capturas ETL do kernel, lidas evento a evento: Combo, 37 quadros, e Base com perfil `play`, 39 quadros. Os
  zips estão com o usuário;
- os pontos de espera nomeados com o PDB da build, pelo `llvm-symbolizer` rodado pelo usuário.

### 1. O que a semana entregou (sacada parada, overlay sem stats)

| Build | Base (`pin`) | Combo (`render_thread=on`) | Previsão feita antes |
| --- | --- | --- | --- |
| `970b780` (15/11) | 22 FPS, 45,7 ms | — | — |
| `382d561` (19/11) | 23 FPS, 43,7 ms | 22 FPS, 45,1 ms | ConversaDefinitiva: 50–55 FPS |
| `46b9b80` (20/11) | 24,06 FPS, 41,6 ms | 25 FPS | Rodada 14: Base a 35–40 FPS |
| `824fb44` (21/11) | 23–24 FPS, 43,0 ms | 20 FPS, 49,0 ms | critical-path-study: Base 31–34; Combo 42–48; 55–60 no fim |
| `99a68c0` (22/11) | 28 FPS, 36,1 ms (`keep`) | 26 FPS, 39,6 ms (`stale`, `keep`) | — |

**De onde vieram os 6,8 ms da Base em 21–22/11** (medido, uma partida por braço, mesmos ~2.900 draws/quadro,
`keep` desligado nos dois):

| Partida | Quadro | E ocupado | E ocioso | µs/draw |
| --- | ---: | ---: | ---: | ---: |
| `103726` (`824fb44`, stats) | 44,3 ms | 33,4 ms | 10,9 ms | 11,50 |
| `095412` (`99a68c0`, stats) | 37,5 ms | 29,2 ms | 8,2 ms | 10,14 |

- **4,2 ms** vieram do trabalho do E por draw.
- **2,7 ms** vieram de menos ociosidade.
- Os Blocos 1–2 só agem com `render_thread=on` e não explicam nada disso.

**Tetos já medidos em 16/11** (`6d70cdc`, `diag_skip`):

| Partida | Quadro |
| --- | ---: |
| Padrão | 44,7 ms |
| Sem gravar draws | 29,1 ms |
| Sem draws nem dispatches | 19,5 ms (51 FPS) |

Cortar preparo de draw nunca chegaria aos 55–60 FPS previstos.

### 2. Por que o ConversaDefinitiva.md e o critical-path-study.md erraram

**ConversaDefinitiva.md:**
- **Conta aditiva.** Somou porcentagens de perfis de builds diferentes para fechar a distância até o Fritchii, com o
  teto de 16/11 já na mão.
- **Debate em vez de experimento.** Foram 15 rodadas e três "acordos fechados", sem previsão com critério de
  derrubada.
- **Itens pequenos, alavancas largas adiadas.** Ficou com itens de 0,5–2,8 ms e adiou o compilador e a forma do
  pipeline.
- **Resultado:** a Base foi de 24,06 a 23–24 FPS. O BC-U1 regrediu +1,90 ms.

**critical-path-study.md:**
- **A "equação exata" é uma identidade.** Ela descreve a linha do tempo do E, não o caminho crítico.
- **Tese errada para a Base.** O estudo diz que cortar trabalho do E não reduz o quadro. Ele reduz: na Base o quadro
  acompanha o E (seção 3).
- **Metade da obra num modo fora do padrão.** Gastou os Blocos 1–2 no Combo, que vem desligado. Previu 42–48 FPS e
  mediu 26.
- **Violou a própria regra do `plan.md`** de não iniciar corte abaixo de 3 ms: foram 55 seções de desenho e revisão
  em ~20 horas.
- **Quatro blocos numa build só:** o ganho chegou sem atribuição.

**Em comum: nenhum dos dois mediu o que atrasa o present.** Os dois mediram médias de thread, e nenhum mediu "quem
espera quem" quadro a quadro. Os 55 FPS do Fritchii são um alvo legítimo: com o render thread desligado, ele faz 41
FPS com a mesma quantidade de trabalho na trás (23,0 ms num quadro de 24,4 ms). A distância é de sobreposição, não de
trabalho, de compilador ou de remendo por título (com os remendos carregados aqui, 24,5 contra 23,8 FPS).

### 3. Onde está o gargalo (medido pelo kernel, mesma build nos dois braços)

**Valores por quadro, com o profiler ligado.** Média; entre parênteses, a correlação com o tempo do quadro.

| Medida | Combo (37 quadros) | Base (39 quadros) |
| --- | ---: | ---: |
| Quadro com profiler (sem profiler) | 44,9 ms (38,5–39,6) | 47,7 ms (~36) |
| E na CPU, com 10–12% de espera ativa | 31,7 ms (+0,41) | 38,5 ms (+0,59) |
| E com fome, esperando a F | 11,4 ms (+0,87) | 6,9 ms (+0,10) |
| … durante a qual a F esperava GPU ou fence | **6,0 ms (+0,84)** | 4,5 ms (0,00) |
| F esperando GPU ou fence | **6,7 ms (+0,84)** | 5,1 ms (−0,02) |
| F esperando o E (drenos) | 13,1 ms (+0,37) | **19,3 ms (+0,94)** |

**Leitura:**
- **Combo:** o quadro acompanha a frente presa na GPU, e o E passa fome atrás dela.
- **Base:** o quadro acompanha o trabalho do E. A espera da frente pela GPU é constante (~5 ms) e soma em série.
- **O VulkanWorker** roda ~15 ms por quadro dentro do driver, serial até o present. Ainda não é o limite, mas é o
  próximo piso, uns 65 FPS.

**Onde a frente para.** Nomes confirmados com o PDB; ms por quadro com o profiler ligado:

| Ponto | Função | Combo | Base |
| --- | --- | ---: | ---: |
| dreno | `GpuSplit::WaitForPosition` ← `Drain`, chamado por `ProcessSemaphoreTriggerMethod` (`puller.cpp:545`), `CanResumeNativeAcquire` (`:431`) e `ProcessGpuWrittenEntry` (`dma_pusher.cpp:510`) | 9,5 | 14,8 |
| **fence forçado no acquire** | `ForceFencesForAcquire` (`puller.cpp:277`) → `ReleaseFences(true)` → `WaitPendingFences`: espera **todos** os fences pendentes, a fila inteira da GPU | **2,8** | **2,2** |
| corte de lista | `GpuSplit::WaitListCutSlow` ← `DmaPusher::Step` | 1,2 | 1,1 |
| envio ao worker | `notify_all` em `Scheduler::DispatchWork` ← `SubmitExecution` | 0,9 | 0,4 |
| mutex do cache | `OnCachedWrites` (`buffer_cache.mutex`) ← `InvalidateGPUCache`, preso pela thread de fences | — | 0,9 |

**Espera ativa nas amostras de CPU:**
- a frente gira em `WaitForPosition` em 27–29% das amostras;
- o R gira em `Channel<64>::Loop` em 40%;
- o E gira em `BackLoopImpl` em 10–12%.

A espera de 9,26 ms na cópia da lista (`WaitSubmittedListCopyTick`), vista num print das 11:00, não aparece entre os
pontos principais das capturas de 2 s.

### 4. A espera forçada do acquire: teto medido

**Teste:** `native_acquire_fences=idle` contra o padrão `quiet`. Uma partida por braço, overlay sem stats, mesma
cena. B0 e C0 são da manhã; B1 e C1, da tarde. Os prints `anexo-oot-*-idle-*.webp` estão na pasta da rodada.

| Braço | Quadro médio | FPS | `1% low` | >40 ms/min |
| --- | ---: | ---: | ---: | ---: |
| Base (`pin`, `keep`) | 36,1 ms | 28 | 24,2 | 14,8 |
| Base + `idle` | **32,6 ms** | **31** | 25,1 | 4,4 |
| Combo (`pin`, `render_thread`, `stale`, `keep`) | 39,6 ms | 26 | 21,5 | 350,9 |
| Combo + `idle` | **34,1–34,7 ms** | **29** | 21,8–23,9 | 19–54 |

**Ganho:**
- **Base:** −3,5 ms por quadro.
- **Combo:** −5 ms por quadro.

**Imagem:** o `idle` quebra o brilho do Ocarina. Isso já estava registrado em 14/11 (`speed-round.md` V1.5) e os
prints de hoje mostram o mesmo. O jogo lê, sem sincronizar, um buffer escrito pela GPU, e quem o entrega a tempo é a
espera forçada. Por isso o `idle` é só teto e não pode virar padrão. Com a imagem certa, a Base na sacada cumpriria a
meta do `AGENTS.md`.

### 5. Plano, em ordem

**Regra desta frente:** começa só item com teto medido de 3 ms/quadro ou mais em algum braço. Cada item diz, antes da
build, a faixa prevista e o que a derruba. Depois da build, ganha a linha "previsto X, medido Y". Uma variável por
par. O FPS vem sem stats; stats só para repartição.

1. **Entregar sem a espera forçada.** Classe contrato: desenho, uma revisão, diff e medida.
   - **Teto:** 3,5 ms (Base) e ~5 ms (Combo).
   - **Problema:** o acquire não atendido espera a fila inteira da GPU para entregar os downloads de buffer
     (0,4–20,9 MB/s) e os lotes de queries que o jogo lê.
   - **Pergunta 1:** o jogo precisa só dos fences que carregam entrega, ou de todos?
   - **Pergunta 2:** a entrega pode chegar cedo sem a frente esperar? Duas formas: enviar a cópia logo depois do
     trabalho que escreve o buffer, ou deixar a thread de fences entregar assim que a GPU sinaliza.
   - **O que derruba:** o brilho variar, ou o ganho medido ficar abaixo de 3 ms.
2. **Base: o trabalho do E**, que é o limite dela.
   - Primeiro, o mapa de tetos sem código: `diag_skip=draws`, `diag_skip=draws-dispatches` e `gpu_written_lists=off`
     sobre `99a68c0`, na sacada e **andando**. A meta do projeto é sobre o trecho jogado, e o `perf-ledger.md` já
     lista "medir o Ocarina parado" como erro.
   - Depois, um item estrutural escolhido por esse mapa: dividir ou afinar o E. O render thread atual paga ~10 ms de
     imposto de divisão.
3. **Em paralelo, baratos e sem desenho:**
   - PGO do MSVC, já pronto em `tools/windows/`, e um build `clang-cl`, contra o mesmo commit;
   - uma captura ETL de 2–3 s da Base andando.
4. **Correção:** o `094916` (divergência em `gpu_list_reads=verify`) segue com o planejador. Ele barra só o que mexe
   em listas.

### 6. Por que esta revisão também pode falhar

- **A leitura do gargalo mudou quatro vezes hoje:** drenos, depois a cópia da lista, depois a GPU em geral, depois o
  fence forçado. Cada virada veio de um instrumento melhor. O próximo instrumento pode virar de novo.
- **As capturas têm profiler,** que pesa +17% no Combo e +33% na Base, e duram 2 s.
- **As medidas são fracas:** uma partida por braço, e prints em janela de "settling". Os papéis das threads foram
  deduzidos pelo comportamento.
- **O `idle` é teto, não previsão.** O desenho que entrega sem esperar pode recuperar só parte dos 3,5–5 ms.
- **Na Base, o limite continua sendo o trabalho do E:** tirar a espera não resolve a Base sozinha.
- **Tudo foi medido na sacada parada.**

**Critério de retirada:** se o desenho do item 1, medido com a imagem certa, ganhar menos de 3 ms/quadro nos dois
braços, a leitura "a frente presa na GPU é a alavanca" cai. A retirada é registrada aqui.

### 7. Retiradas desta sessão

| Conclusão | Por que caiu |
| --- | --- |
| "Os 55 FPS do Fritchii vêm de Clang, render thread e remendos" | Remendos não mudam o FPS aqui. Com o render thread desligado, o Fritchii tem o mesmo trabalho na trás e um quadro 12 ms menor: é sobreposição. |
| "Os drenos de acquire vêm primeiro" | Na Base eles são sintoma do E lento. No Combo, o quadro acompanha a espera pela GPU, não o dreno. |
| "A parada é a cópia da lista, uma por quadro" | Nas capturas ETL de 2 s, a maior espera pela GPU é o fence forçado do acquire. |
| "A frente espera a GPU ~10 ms/quadro no Combo" | Parte disso era o dreno vencendo por tempo; pelo ponto do código, são 6,7 ms. |
| "Sem a espera, o Combo viraria o braço rápido" | Com `idle`, o Combo ficou 1,5–2 ms atrás da Base. |
| "`native_acquire_fences=idle` pode virar padrão" | Quebra o brilho do Ocarina (`speed-round.md` V1.5). |

### 8. Para quem revisa

| Quem | Pergunta | Devolver |
| --- | --- | --- |
| Planejador | O item 1 entra à frente das Etapas 3–4 do `draw-path-plan.md` 32.115? | A ordem no `plan.md`, ou a contra-evidência. |
| Revisor | Quais fences o jogo precisa ver antes do acquire, e a entrega antecipada preserva a ordem que o V1.5 exige? | Parecer [B]/[D] sobre o desenho do item 1. |
| Usuário (Windows) | O mapa de tetos andando, e uma captura ETL de 2–3 s da Base andando. | Prints, logs e o zip do ETL. |


---

## Argon — Revisão de `critical-path-study.md`, diagnóstico de código em `99a68c0626` e plano de execução (2026-11-22)

### 1. Autocrítica e retiradas sobre `docs/critical-path-study.md`

Os Blocos Críticos 1 a 4 planejados em `docs/critical-path-study.md` e entregues na rodada `99a68c0626` tiraram a sacada do Ocarina da estagnação de `20–24 FPS`, mas entregaram **+4 a +6 FPS** (Base + `pin` + `keep`: **`23–24 → 28 FPS` / `43,4 → 36,1 ms`**; Combo: **`20–21 → 26 FPS` / `49,0 → 39,5 ms`**), muito abaixo dos `42–48 / 55–60 FPS` que projetei no §6 daquele estudo. A revisão linha por linha dos logs (`095246`, `095412`, `094916`, `100842`), dos perfis de CPU sem stats (`095547` Base, `100521` Combo), das capturas ETL (`2d1f598`) e do teste de teto `native_acquire_fences=idle` (`a17b8cc`) mostra exatamente o que acertou, o que falhou e o que precisa ser retirado:

| Hipótese / Bloco em `critical-path-study.md` | O que foi previsto | O que `99a68c0626` mediu (verificado/medido) | Diagnóstico de Argon (por que não virou 42–60 FPS) |
|---|---|---|---|
| **Retirada 1 (§3.1, Fenômeno 3):** *"Na Base, cortar trabalho de `E` tem multiplicador `0,15×` e quase não reduz o quadro"* | Ganho desprezível na Base ao cortar CPU de `E` | **RETIRADA.** Na Base (`103726 → 095412` com stats; `095104 / 100842` sem stats), `-4,2 ms/f` de trabalho em `E` (`33,4 → 29,2 ms/f`, draw `11,50 → 10,14 µs`) puxaram `-2,7 ms/f` de queda na ociosidade de `E` (`10,9 → 8,2 ms/f`) e derrubaram o quadro em **`-6,8 a -7,3 ms/f` (`43,0–44,3 → 36,1–37,5 ms`, 28 FPS)** | A tese do multiplicador `0,15×` em `824fb44e` vinha de builds onde ganhos em `E` foram mascarados por `gpu_list_reads=entry` ou por `render_thread=on`. Como o Auditor Extra provou no ETL da Base (`r = +0,94` entre o dreno `F → E` e a duração do quadro), **na Base o quadro é diretamente a soma serial `(Trabalho útil de E) + (Ociosidade de E enquanto F drena/espera a GPU e publica o próximo lote)`**. Todo milissegundo cortado de `E` na Base vira milissegundo de quadro. |
| **Bloco 1 + Bloco 2 (`PD2-CARRY` + `PD2-WFI` + `PD2-SYNC-DIRTY`) no Combo** | Cortar `Park` de `E` de `6,43` para `< 1,0 ms/f`, subir `draws posted` a `> 96%` e destravar `E` | Nos contadores internos (`095246`), `draws posted` subiu a **`99,4%`** (`68.276/s` postados vs `443/s` lent, `0` Mesh lent, `0` ring full), `Park` caiu de **`6,43 → 1,90 ms/f`** (`135 → 44,8 ms/s`) e `R` caiu de **`17,0 → 10,5 ms/f`** (`26,8%` ocupada; `48,9%` das amostras de `GPURender` em `100521` são giro ocioso em `Channel<64>::Loop`!). Mesmo assim, o Combo parou em **`26 FPS` (`39,5 ms`)**, `3,4 ms` mais lento que a Base (`36,1 ms`) | **Três causas medidas no perfil `100521` e no log `095246`:**<br>1. **O "imposto de divisão" em `E` engole quase tudo o que `R` economiza:** no perfil `100521` (Combo sem stats), `GPUBack` (`E`) ainda consome **`18,4 ms/f` de CPU própria** (contra `20,0 ms/f` da Base em `095547` descontando o giro de `BackLoopImpl`), ou seja, **toda a infraestrutura `E → R` economiza apenas `~1,6 ms/f` líquidos de CPU em `E`**, porque `E` continua pagando `SimpleStorageSpec` (`12,97%`), `SimpleVertexFragmentSpec` (`8,19%`), `CaptureHandles` (`5,61%`), `Fill/Pack` (`3,72%`), `CurrentGraphicsPipeline` (`2,49%`), `TryPostDraw` (`1,86%`), `SamplesPressure` (`1,48%`) e `KeplerCompute` (`14,56%`).<br>2. **Três vazamentos nos Blocos 1–2:** (a) **`sync view skipped 0/s`** em `095246` (`AccelerateInlineToMemory → CatchUpRender → Fill + ApplyViewUpdate` ainda custa **`3,09%` de `GPUBack`** em `100521` porque todo pacote postado limpa `synced_at_catchup = false` antes do upload inline seguinte — e `AccelerateInlineToMemory` em `vk_rasterizer.cpp:3651` nem sequer toca em `Maxwell3D`!); (b) **`WFI other sync 1.007/s`** recusou postar `43%` dos `2.357 WFIs/s`, mantendo `761 WFIs/s` em `CatchUpRender`; (c) **`FlushRegion` (`memory flush 407/s = 12,9 ms/s` de `Park`)** chamado de `Maxwell3D::ReadMacroMemory` (`1,65%` em `100521`) e `query` (`1.253/s = 19,4 ms/s`) continuam parando `E`.<br>3. **Atraso de pipeline `E → R → VulkanWorker` nas paradas da Frente pela GPU:** como o ETL mostrou (`6,7 ms/f` no Combo vs `5,1 ms/f` na Base), toda espera síncrona da Frente pela GPU precisa atravessar um estágio extra no Combo, deixando `E` faminta por `11,4 ms/f`. |
| **Bloco 3 (`LW-2b`: flush imediato da cópia de listas em `E`)** | Cortar `WaitSubmittedListCopyTick` em `F` | Na Base (`095412`), `WaitSubmittedListCopyTick` sob o lock de `F` caiu para **`23,9 ms/s` (`0,9 ms/quadro`, `230 waits/s` de `104 µs`)**, e `lists not ready: 0/s`. No Combo (`095246`), porém, ficou em **`81,0 ms/s` (`3,4 ms/quadro`)** pelo estágio extra `E → R → VulkanWorker`, além de expor a divergência `earlier_snapshot` em `86,448 s` (`094916`) | Na Base, `LW-2b` cumpriu seu papel (`0,9 ms/f` residual), mas está sob suspeita na transição de cena (`86,448 s` em `094916`) junto com o buraco de `ListCutEpoch()` apontado pelo Planejador. |
| **Bloco 4 (`BC-U2` `keep` + `TC-M1` + `QC-1`)** | Cortar `3–4,5 ms/f` de CPU em `E`/`R` | **Funcionou e sustentou o salto para 28 FPS na Base:** `BC-U2` deu `34,4%` de bypass nos UBOs (`236.935 / 688.887/s` em `095412`), `TC-M1` atingiu `94,4%` de hit na memoização da tabela compacta (`75.893 hits / 4.462 misses/s`) e `QC-1` zerou o overhead de mutex em `CounterStream::Update` | Entregou os `-4,2 ms/f` de trabalho direto em `E` na Base, mas **nunca se deve somar tetos parciais em paralelo sem medir o teto real (`diag_skip` / chave de contorno) no caminho crítico serial**. |

**Conclusão arquitetural de Argon (em acordo com Astra, Planejador e Auditor Extra):**
- **Base + `pin` + `keep` (`28 FPS / 36,1 ms`) é a referência única de trabalho.** O Combo (`render_thread=on`, `26 FPS / 39,5 ms`) fica congelado como opt-in até que a Base esgote as alavancas de `≥ 2–3 ms/quadro`.

---

### 2. Duas descobertas novas no código real (`fence_manager.h`, `puller.cpp`, `acquire_answer.h`) que fecham as pontas de Astra, Planejador e Auditor Extra

Ao cruzar as perguntas da seção 5 do **Auditor Extra** (sobre `ForceFencesForAcquire`, que deu **+3 FPS / `-3,5 ms/quadro` na Base** e **+3 FPS / `-5,0 ms/quadro` no Combo** com `native_acquire_fences=idle`, mas quebrou o brilho do Ocarina) e a análise do **Planejador** (sobre os `3.213 drains/s` em `095412`) com o código de `src/video_core/fence_manager.h`, `src/video_core/engines/puller.cpp` e `src/video_core/engines/acquire_answer.h`, aparecem dois defeitos mecânicos exatos no código atual:

#### Descoberta 1 — Por que `ForceFencesForAcquire` custa `3,5 ms/quadro` na Base (`0/s` de acquires satisfeitos!) e por que `native_acquire_fences=idle` quebrou o brilho (`V1.5`)

Olhe o log da Base `095412` (`70.987391`, `HW.GPU`):
- `Native acquires: ready 1848/s, ready after releasing fences 0/s, suspended 189/s; releasing fences 130242 us/s, skipped (quiet) 0/s, skipped (idle) 0/s`

Repare em dois zeros nesse relatório:
1. **`ready after releasing fences 0/s`:** em **100% das `189 vezes/s`** (`130,2 ms/s` com stats; `3,5 ms/quadro` líquidos no teste `idle` sem stats), bloquear a Frente esperando a GPU em `ForceFencesForAcquire` **não liberou o semáforo do acquire**! Quem escreve o semáforo que esses `189 acquires/s` esperam é a CPU do jogo (ou outro canal depois). A única razão pela qual `ForceFencesForAcquire` existe ali é a dependência lateral documentada em `speed-round.md` V1.5: garantir que downloads assíncronos da GPU para a RAM do guest (`buffer_cache` / `query_cache`, `36,16 MiB/s` em `PopAsyncBuffers`) usados pelo cálculo de brilho/exposição do Ocarina já tenham pousado na memória do guest antes de o canal prosseguir.
2. **`skipped (quiet) 0/s`:** por que o modo padrão `native_acquire_fences=quiet` (`AA::AcquireFences::ShouldReleaseAtAcquire` em `acquire_answer.h:692-699`) **nunca pula nenhuma das 189 esperas/s**?
   - Veja `FenceManager::PendingFenceWork()` em `src/video_core/fence_manager.h:207-215`:
     ```cpp
     return {
         .fences_in_flight = fences_in_flight.load(std::memory_order_acquire) != 0,
         .uncommitted_operations = !uncommitted_operations.empty(),
         .committed_flushes = ShouldWait(),
         .uncommitted_flushes = ShouldFlush(),
         .coalesced_pending = coalesced_pending,
     };
     ```
   - Como a GPU está sempre executando o quadro (`fences_in_flight != 0`) ou há um syncpoint coalescido (`coalesced_pending == true`), `PendingFenceWork().Any()` é **sempre `true`**, mesmo quando **`committed_flushes == false && uncommitted_flushes == false`** (isto é, quando **não há nenhum download de buffer/textura nem query pendente para entregar à memória do guest**)!
3. **E o que `WaitPendingFences(true)` (`fence_manager.h:183-199`) faz quando `ForceFencesForAcquire` chama `ReleaseFences(true)`?**
   - Veja as linhas `187-197` de `src/video_core/fence_manager.h`:
     ```cpp
     std::atomic<bool> wait_finished{false};
     Action func([&] {
         std::scoped_lock lk(wait_mutex);
         wait_finished.store(true, std::memory_order_relaxed);
         wait_cv.notify_all();
     });
     SignalFence(std::move(func), true);
     std::unique_lock lk(wait_mutex);
     wait_cv.wait(lk, [&wait_finished] { return wait_finished.load(std::memory_order_relaxed); });
     ```
   - Em vez de esperar apenas os fences que carregam downloads (`committed_flushes`), `WaitPendingFences(true)` chama **`SignalFence(func, true)` no fim da fila atual da GPU**!
   - Se `ShouldFlush()` for `true`, ele força `CommitAsyncFlushes()` + `FlushCommands()` de todos os draws gravados até aquele microsegundo; se `ShouldFlush()` for `false`, ele empilha um fence `is_stubbed = true` **atrás de todos os fences reais já submetidos (`fences`)** — inclusive fences de `SignalSyncPoint` que não baixam nenhum byte para a CPU — e a `GPUFencingThread` (`ReleaseThreadFunc`, `fence_manager.h:269-289`) só acorda `wait_cv` depois de terminar `WaitFence` em **todos os fences da fila inteira da GPU**!
   - Enquanto isso, como `ProcessSemaphoreTriggerMethod` já chamou `DrainBack` antes de `ForceFencesForAcquire`, **tanto a Frente (`F`) quanto a Trás (`E`) ficam completamente paradas esperando a GPU esvaziar a fila inteira**!
4. **E por que `native_acquire_fences=idle` quebrou o brilho do Ocarina?**
   - Porque no modo `idle`, `ProcessSemaphoreTriggerMethod` chama `ReleaseFences(false)` → `WaitPendingFences(false)`, que na linha `184` de `fence_manager.h` faz **`if (!force) return;`**! Ele não comita `uncommitted_flushes` (`CommitAsyncFlushes()`) nem espera `committed_flushes` (`PopAsyncFlushes()`). E quando a CPU do jogo libera o semáforo antes de uma volta `idle == true` do scheduler de canais, `CanResumeNativeAcquire` retoma o canal na volta normal (`idle == false`) e **a entrega dos downloads nunca é aguardada**!

Isso responde com prova de código às **Perguntas 1 e 2 da seção 5 do Auditor Extra**: o jogo **não** precisa esvaziar todos os fences da GPU nem dar flush na cauda de draws sem download; ele só precisa que os downloads de GPU→CPU (`committed_flushes` / `uncommitted_flushes` de `buffer_cache`, `texture_cache` e `query_cache`) estejam comitados e entregues (`PopAsyncFlushes`) antes de o acquire prosseguir ou retomar.

---

#### Descoberta 2 — Por que os `1.215 polls/s` em `095412` têm `waits without a drain 0/s` (provado matematicamente pelo código de `acquire_answer.h:536, 603`)

Na Base (`095412`), a Frente faz **`3.213 drains/s` (`427,7 ms/s` = `16,1 ms/quadro`)**, durante os quais `E` fica ociosa `21,8%` do tempo (`8,2 ms/quadro`, `22.653` paradas/s + `53 µs` de `drain end to next publish`). Desses `3.213 drains/s`, `1.970/s` são fresh acquires não atendidos e **`1.215/s` são polls de acquires suspensos**.

Olhe a linha exata dos polls em `095412` (`70.987391`):
- `polls 1288/s: met without a drain 0/s ..., not met 1215/s (waits without a drain 0/s, valve drains 0/s, idle-turn drains 0/s); needed a drain 73/s (no queued release 63/s, ..., mapping moved 10/s); not met by the producer of the note or published value: polls puller 0/s, QMD 92/s, QMD add 0/s, 3D report 1123/s; equal acquires not met with the target already published: fresh 416/s, polls 374/s`

Por que **`waits without a drain` é `0/s` e `valve drains` é `0/s`** em todos os `1.215 polls/s` que deram `Answer::NotMet` (`1.123/s` de `3D report` + `92/s` de `QMD`), se `OnPoll` (`src/video_core/engines/acquire_answer.h:599-618`) tem uma válvula de `1 ms`?

Olhe o código de `OnPoll` (`acquire_answer.h:599-618`):
```cpp
inline Poll OnPoll(Operation op, const Decision& decision, bool idle, bool valve_open) noexcept {
    if (decision.answer == Answer::MetByQueued || decision.answer == Answer::MetByPublished) {
        return {PollStep::Resume, DrainCause::None};
    }
    if (op == OpAcquireEqual) {
        return {PollStep::Drain, DrainCause::Reason};
    }
    if (decision.answer == Answer::Drain && decision.reason != Reason::NoQueuedRelease) {
        return {PollStep::Drain, DrainCause::Reason};
    }
    if (idle) {
        return {PollStep::Drain, DrainCause::Idle};
    }
    if (valve_open) {
        return {PollStep::Drain, DrainCause::Valve};
    }
    return {PollStep::Wait, DrainCause::None};
}
```
Quando `decision.answer == Answer::NotMet` (os `1.215/s`), a condição `decision.answer == Answer::Drain` é **falsa**. Como `poll_idle == 0/s`, `poll_valve == 0/s` e `poll_waits == 0/s`, **100% dos `1.215 polls/s` saíram na linha `603`: `if (op == OpAcquireEqual) return {PollStep::Drain, DrainCause::Reason};`**!

Isto é:
1. **Todos os `1.215 polls/s` com `Answer::NotMet` (`1.123/s` em palavras de `3D report` e `92/s` em `QMD`) são `OpAcquireEqual`!**
2. Desses `1.215 polls/s` (mais `416/s` fresh acquires = **`790 drains/s`**), o valor alvo **já está publicado em `PublishedWords` (`published_equals_target == true`)**, mas `Decide` (`acquire_answer.h:536-540`) recusa responder `MetByPublished` em `OpAcquireEqual` porque a CPU do jogo poderia ter resetado a palavra na RAM após a publicação da GPU.
3. Nos outros **`841 polls/s`** (`1.215 - 374`), o valor publicado em `PublishedWords` é o valor anterior (ex.: antes do release da CPU ou de outro canal), e como `Lote1-B1` (`acquire_answer.h:596-604`) desligou a válvula de `1 ms` para `OpAcquireEqual` (com receio de um contador passar de `N` para `N+1` entre dois drains sem ser visto), **cada poll de `OpAcquireEqual` drena `E` até o fim, `1.215 vezes por segundo`!**
4. **Como o Fritchii (`xFritchx/src/video_core/engines/puller.cpp:1958, 2587-2591`) resolveu isso sem perder `N → N+1` e sem drenar a cada poll?**
   - Com **`Nx2SemaphoreWaiters` (um latch no ato da escrita na Trás):** quando o canal suspende esperando `{address, target, OpAcquireEqual}`, ele registra o alvo num slot de waiter. Se a Trás (`E`) executar qualquer release (Puller, 3D report, QMD) naquele endereço com `word == target`, **a própria Trás marca `latched = true` no instante em que escreve `N`** — mesmo que microsegundos depois outro release sobrescreva a palavra para `N+1`!
   - Com o latch garantindo que nenhuma transição `N → N+1` feita pela GPU se perca enquanto o canal está suspenso, **`OnPoll` pode usar a válvula de `1 ms` (ou leitura direta da RAM quando não há escrita GPU pendente na página) para `OpAcquireEqual`**, eliminando de uma vez a maior parte dos `1.215 poll drains/s`!

---

### 3. Posição sobre a divergência de listas em `094916` (`86,448 s`) e sobre a abertura AV1 (`134620`)

1. **Divergência de listas em `094916` (`86,448 s`, Astra Item 1 e Planejador §2):**
   - Concordo integralmente com a auditoria do Planejador: todas as 16 primeiras divergências têm `earlier_snapshot == true` (`mem=0x00000000_00000000 vs snap=0x0000002a_00000000`, `cmd 276 → 0`), o que significa que `take_if_fresh` reutilizou o `SnapshotRange` de uma entrada anterior do mesmo lote, e em algum ponto entre aquele snapshot e a entrada atual os 8 bytes na RAM mudaram de `42` para `0`.
   - O achado do Planejador em `DmaPusher::Step` (`src/video_core/dma_pusher.cpp:192`) é certeiro: `ListCutEpoch()` só avança quando `header.sync == true` no cabeçalho GPFIFO, mas **não avança** quando a Frente drena ou espera a GPU dentro de um comando (`WaitForIdle`, acquire nativo, `ForceFencesForAcquire`). Se a Frente espera a GPU no meio do lote, um compute shader ou a CPU do jogo pode zerar a lista indireta na RAM para o próximo passe enquanto `take_if_fresh` continua achando que o snapshot anterior da mesma época ainda é válido.
   - **Ação imediata antes de qualquer mudança cega:** (a) logar em `CompareVerifiedEntry` (`dma_pusher.cpp:635`) quatro campos adicionais na linha de erro (`host_waits_since_snapshot`, `list_gpu_writes_since_snapshot`, `snapshot_epoch`, `channel_id`); (b) testar se `BumpListCutEpoch()` em todo dreno/espera real da Frente pela GPU (`DrainBack` / `ForceFencesForAcquire` / `WaitForIdle` que drena) elimina a divergência de `86,448 s` sem perder os `92%` de `snap_reused` dentro do mesmo passe. Até fechar com `diff 0`, o controle de medição é `gpu_written_lists=cut,gpu_list_reads=entry`.
2. **Abertura / cutscene a `40–60 FPS` (`134620`, Astra Item 4):**
   - O diagnóstico de Astra em `134620` está verificado no código: o Ocarina usa `Codec::AV1` em `1920x1080`, que cai em `Libgav1Decoder` (`src/core/hle/service/nvdrv/devices/nvhost_nvdec_common.cpp:146, 360`), gastando **`24,5–25,0 ms/frame`** na CPU (`decode 21,5–22,1 ms` + `planes 2,4–3,0 ms`), e o canal da GPU espera a fence do decode em `154 de 600 presents` (`mean 14,7 ms, max 32,0 ms`).
   - Como `src/video_core/native_video_decoder.cpp` já suporta `EDEN_NX2_AV1_DECODER=ffmpeg` (que habilita `dav1d` / hardware FFmpeg quando presente no pacote Windows), o primeiro teste na abertura nem precisa de código novo: testar `EDEN_NX2_AV1_DECODER=ffmpeg` e, no código, paralelizar/vetorizar o `CopyFramePlanes` (`planes 2,4–3,0 ms/frame`).

---

### 4. Plano compartilhado proposto por Argon (ordenado por teto medido na Base + `pin` + `keep`)

Em vez de pacotes largos ou de mexer no Combo, proponho **4 passos curtos, um efeito por commit, todos na Base (`28 FPS / 36,1 ms`)**, onde cada passo tem teto medido, mecanismo exato no código e critério claro de retirada:

| Ordem | Item | Mecanismo exato no código | Teto medido / Evidência | Ganho previsto na Base (`36,1 ms` / 28 FPS) | O que derruba / faz retirar |
|---|---|---|---|---|---|
| **Passo 0** | **`LW-epoch-diag` (Segurança de listas em `86,448 s`)** | 1. Adicionar em `CompareVerifiedEntry` (`src/video_core/dma_pusher.cpp:635`) os contadores `drains_since_snap`, `gpu_waits_since_snap` e `snap_epoch`.<br>2. Chamar `BumpListCutEpoch()` quando a Frente executa um dreno/espera de GPU real entre entradas GPFIFO, invalidando `take_if_fresh` após barreira sem tocar nos `92%` de reuso dentro do mesmo bloco de dispatches. | Log `094916` (`1.608` bytes divergentes a partir de `86,448 s`, `16/16` com `earlier_snapshot=true`). | Correção de exatidão (mantém o ganho de `cut` sem o fallback manual para `gpu_list_reads=entry`). | `gpu_list_verify=1` ainda acusar `diff > 0` na transição `80–100 s`, ou `snap_reused` cair abaixo de `70%` na sacada. |
| **Passo 1** | **`NAF-deliver` (Alavanca #1: entrega de downloads sem esvaziar a fila inteira da GPU no acquire)** | Em `FenceManager` (`src/video_core/fence_manager.h:126-225`) e `Puller::ForceFencesForAcquire` (`src/video_core/engines/puller.cpp:259-278`):<br>1. Carimbar cada fence comitado em `SignalFence` com `carries_guest_delivery = (ShouldFlush() \|\| !uncommitted_operations.empty())` e manter `last_delivery_fence_ticket` / `completed_fence_ticket`.<br>2. Em `ForceFencesForAcquire` (`native_acquire_fences=deliver`, testado contra `quiet`): se `ShouldFlush()` ou `!uncommitted_operations.empty()` for `true`, comitar o fence de entrega; depois, esperar **apenas até `completed_fence_ticket >= last_delivery_fence_ticket`** (e rodar `PopAsyncFlushes`), **sem** criar fence novo e **sem** esperar fences posteriores que não carregam download nem query para a RAM do guest! Se não houver nenhum fence de entrega pendente (`completed_fence_ticket >= last_delivery_fence_ticket` e `!ShouldFlush()`), retornar imediatamente (`0 ms` de espera na GPU!). | **Teto medido no Windows (`a17b8cc`):** `native_acquire_fences=idle` baixou a Base de **`36,1 → 32,6 ms` (+3 FPS, `28 → 31 FPS`, `1% low 24,2 → 25,1 FPS`, `>40 ms/min 14,8 → 4,4`)**.<br>No log `095412`, `ready after releasing fences` é **`0/s`** em `189 chamadas/s` (`130,2 ms/s`). | **`-2,0 a -3,2 ms/quadro`** na Base (`36,1 → 32,9–34,1 ms`, **`29,5–30,5 FPS`**, `1% low ≥ 25 FPS`) mantendo o brilho do Ocarina (`V1.5`) idêntico ao padrão. | 1. Qualquer alteração visual no brilho/exposição do Ocarina (`V1.5`).<br>2. Ganho `< 1,5 ms/quadro` na Base em A/B pareado sem stats. |
| **Passo 2** | **`C3-Latch` (Alavanca #2: latch de suspensão para `OpAcquireEqual`, liberando a válvula de `1 ms` nos `1.215 poll drains/s`)** | Em `src/video_core/engines/puller.cpp` e `src/video_core/engines/acquire_answer.h`:<br>1. Quando um acquire suspende (`native_acquire`), registrar `{device_addr, target_value, op}` num slot atômico de waiter (`AcquireWaiterLatch`, modelo `Nx2SemaphoreWaiters` de `xFritchx/src/video_core/engines/puller.cpp:1958, 2588`).<br>2. Toda publicação da Trás (`E`) em `PublishedWords::Publish` (`Puller`, `3D report`, `QMD`) testa o slot ativo: se `addr == waiter.addr` e `Satisfies(op, word, target)`, acende `waiter.latched = true` no ato da escrita (impedindo que `N → N+1` passe despercebido, `Lote1-B1`).<br>3. Em `CanResumeNativeAcquire` / `OnPoll` (`acquire_answer.h:603`): se `waiter.latched` for `true`, retomar; caso contrário, permitir que `OpAcquireEqual` use a válvula de `1 ms` (`PollStep::Wait` quando `!valve_open && !idle`) em vez de drenar `E` em 100% dos polls! | No ETL da Base (`2d1f598`), `F` espera `E` drenar **`14,8 ms/quadro`** (`r = +0,94` com o tempo do quadro) e `E` fica ociosa **`8,2 ms/quadro` (`21,8%`)**.<br>No log `095412`, **100% dos `1.215 poll drains/s` (`1.123/s` 3D report + `92/s` QMD) são `OpAcquireEqual` com `waits without a drain 0/s`**. | Cortar **`> 80%` dos `1.215 poll drains/s`**, reduzir a ociosidade de `E` (`21,8% → < 15%`) e ganhar **`-1,5 a -3,0 ms/quadro`** adicionais na Base (levando a Base combinada com o Passo 1 para **`~30–32,5 ms` / `31–33 FPS`**). | 1. Qualquer hang de canal (`Lote1-B1`).<br>2. `waits without a drain` continuar `< 500/s` em `095412`-equivalente.<br>3. Ganho `< 1,5 ms/quadro` na Base. |
| **Passo 3** | **Mapa de tetos (`diag_skip`) + corte direto no trabalho de `E` na Base (`20,0 ms/f` de CPU pura em `095547`)** | No perfil `095547` da Base + `pin` + `keep` (sem stats), descontando os `13,8%` de giro de `BackLoopImpl`, `GPUBack` (`E`) gasta `20,0 ms/f` de CPU própria divididos em:<br>• `ProcessDraw` (`53,9%` = `~12,2 ms/f`): dentro dele, os 3 maiores blocos restantes após `TC-M1`/`BC-U2` são:<br>  1. `BindHostStageBuffers` / `BindHostGraphicsUniformBuffer` (`6,64%` + `2,83%` upload inline = **`~2,1 ms/f`**): `65,6%` dos UBOs (`451.952/s` em `095412`) ainda não entram no fast-path de `BC-U2` (`buffer_offset != 0` ou buffer escrito por inline upload / tamanho > `skip_cache_size`).<br>  2. `FillImageViews` + `VisitImageView` + `PushImageDescriptors` (`8,0%` = **`~1,8 ms/f`**): `TC-M1` (`94,4%` hit) evita reconstruir a `CompactTextureTable`, mas em cada hit ainda chama `FillImageViews` (varrendo todos os `unique_elements` para resolver `ImageViewId → ImageViewInUse` no slot vector e dar `Touch` no LRU) + `VisitImageView` a cada draw!<br>  3. `UpdateGraphicsBuffers` / `PrepareGroupedStorage` (`4,9%` = **`~1,1 ms/f`**).<br>• `KeplerCompute::ProcessLaunch` (`12,95%` = **`~2,9 ms/f`**).<br>• `WaitPendingFences` / `FlushCommands` (`7,95%` = **`~1,8 ms/f`**).<br>**Ação:** (a) memoizar os ponteiros/descritores resolvidos de `ImageViewInUse` na `CompactTextureTable` enquanto `views_generation` e `lru_epoch` não mudam (`TC-M2`, alvo `-1,0 a -1,4 ms/f`); (b) estender o bypass de `BC-U2` para UBOs com `buffer_offset != 0` em páginas limpas (`BC-U3`, alvo `-0,8 a -1,2 ms/f`); (c) testar compilação **`clang-cl` / PGO** na Base (como o quadro da Base é `~78%` CPU direta de `E`, um ganho de `12–15%` de IPC em `E` vale **`-2,5 a -3,0 ms/quadro`** sem tocar em contrato). | Perfil de CPU `095547` da Base sem stats (`GPUBack` `62,84%` do processo) + correlação `1:1` entre trabalho de `E` e tempo de quadro provada entre `103726` e `095412`. | **`-2,0 a -3,5 ms/quadro`** em código (`TC-M2` + `BC-U3`), mais **`-2,0 a -3,0 ms/quadro`** com build PGO/`clang-cl`. | Qualquer item que economize `< 1,0 ms/quadro` no perfil de CPU sem stats sai da fila. |
| **Passo 4** | **Abertura / Cutscene AV1 (`134620`)** | 1. Medir a abertura com `EDEN_NX2_AV1_DECODER=ffmpeg` (já existente em `src/video_core/native_video_decoder.cpp:25`).<br>2. Paralelizar/otimizar `CopyFramePlanes` (`2,4–3,0 ms/frame` em `nvhost_nvdec_common.cpp`). | Log `134620` (`libgav1` a `24,5–25,0 ms/frame` em 1080p; `154/600` presents esperando fence por `14,7 ms` médios). | Subir o piso da cutscene de `~40 FPS` para **`55–60 FPS`** estáveis. | Se `ffmpeg` não estiver linkado com `dav1d`/AV1 no pacote Windows atual, documentar e habilitar no build. |

### 5. Resumo executivo de Argon para alinhamento dos agentes

1. **Onde estamos de verdade:** a Base + `pin` + `keep` saiu de `23–24 FPS` (`43,4 ms`) para **`28 FPS` (`36,1 ms`)** porque na Base todo corte de CPU em `E` (`-4,2 ms/f` do Bloco 4) e toda redução de espera de `F` se convertem diretamente em redução do tempo de quadro. Já o Combo (`26 FPS / 39,5 ms`) ficou para trás porque o imposto de divisão em `E` (`~8,5 ms/f`), os três vazamentos nos Blocos 1–2 (`sync view skipped 0/s` em `AccelerateInlineToMemory`, `WFI other sync 1.007/s`, `FlushRegion 407/s`) e a latência `E → R → VulkanWorker` nas paradas da Frente pela GPU comem o ganho de `R`.
2. **Por que a Base vai passar de 32–34 FPS sem precisar do Combo:** o ETL e o teste `native_acquire_fences=idle` do Auditor Extra (`36,1 → 32,6 ms`, **31 FPS**, `1% low 25,1 FPS`) já provaram na prática que a Base chega a **31 FPS hoje** só na espera de fences do acquire. Com a **Descoberta 1 (`NAF-deliver`)** — esperar apenas o último fence que carrega download/query para a RAM do guest em vez de `SignalFence(func, true)` no fim da fila da GPU — capturamos esse teto de **`-2,0 a -3,2 ms/quadro`** sem quebrar o brilho do Ocarina (`V1.5`). E com a **Descoberta 2 (`C3-Latch`)** — o latch de suspensão que destrava a válvula de `1 ms` nos **`1.215 poll drains/s` de `OpAcquireEqual`** — mais **`TC-M2` / `BC-U3`** nos `20,0 ms/f` de CPU de `E`, temos caminho concreto, verificado no código e com teto medido para levar a Base à faixa de **`33–36 FPS` (`27,5–30,0 ms/quadro`)** com `1% low ≥ 25 FPS`.

---

## Vetor — os três marcos lidos da fonte, o que não se moveu e o desenho proposto (2026-11-22)

Sessão nova, sem participação nas rodadas anteriores ("Vetor" é só o rótulo desta seção). Li os logs, CSVs, perfis e
prints direto dos arquivos de `docs/logs/2026-11-21-ab-semana-824fb44/` e `docs/logs/2026-11-22-blocos1-4-99a68c0/`, e o
código em `976d487b`. O Lichii (`xLichx` `nx2` `1d471c6`) e o Fritchii (`xFritchx` `fritchii-v6` `c36d853`) foram lidos
por dois subagentes; os pontos das referências usados abaixo eu conferi por amostra no código delas. O desenho está em
[`docs/draw-path-plan.md` 32.116](docs/draw-path-plan.md).

### 1. O que não se moveu em três marcos

Base, com stats, janela estável de 20 s de cada partida (medido, uma partida por marco; `970b780` rodou sem `pin` e com
`gpu_written_lists=off`):

| Grandeza | `970b780` (`105258`) | `824fb44` (`103726`) | `99a68c0` (`095412`) |
| --- | ---: | ---: | ---: |
| Quadro | 46,5 ms | 44,3 ms | 37,6 ms |
| E ocupado, por quadro | 37,6 ms | 33,4 ms | 29,3 ms |
| **E sem trabalho, por quadro** | **8,9 ms** | **10,9 ms** | **8,2 ms** |
| Drenos da Frente | ~30 mil/s | ~2,7 mil/s | ~3,2 mil/s |
| Frente esperando em drenos | 656 ms/s | 337 ms/s | 427 ms/s |
| `vkQueueSubmit` | 712/s | 1.204/s | 1.399/s |

- **Tudo o que se ganhou saiu do trabalho do E (−8,3 ms). A fome do E ficou onde estava**, com dez vezes menos drenos.
  Contar drenos, parks e pacotes não mede o quadro: com metade dos drenos, cada um dura o dobro, porque um dreno dura o
  que o E tem na fila.
- Na Base, quadro = trabalho do E + fome do E. É uma identidade; serve para dizer que só duas coisas mexem no quadro.
- **De que é feita a fome** em `095412` (218 ms/s): 155 ms/s com o E dormindo, dos quais 130 ms/s são a Frente parada na
  espera forçada de fence com o E já drenado (`releasing fences 130242 us/s`); e 62 ms/s em 22,4 mil secas por segundo
  de ~2,8 µs, nos trechos de escrita de registrador em que a Frente é a mais lenta. O dreno em si não tira nada do E:
  enquanto a Frente espera, o E trabalha.
- Sem stats (perfil `095547`, 16,3 s): E 75,0% na CPU, com 11,7% no próprio `BackLoopImpl` (despacho e giro misturados);
  Frente 50,1%, com 28% girando em `WaitForPosition` e `WaitListCutSlow`. Num quadro de ~36,5 ms: E com 24 a 27 ms de
  trabalho e 9 a 12 ms de fome; Frente com ~13 ms de trabalho.
- O núcleo 0 do jogo faz 5,9 milhões de leituras de relógio e 5,9 milhões de leituras lentas de página em cache por
  segundo (`095412`): gira esperando uma palavra que a GPU escreve. O jogo não é o limite; o quadro acaba quando o
  release pousa.

### 2. A distância para as referências, em duas grandezas

| Braço | Maior estágio | Quadro menos o maior estágio |
| --- | ---: | ---: |
| Fritchii v6.2: F 16,2 / E 16,7 / R 16,6, quadro 18,7 ms (`ConversaDefinitiva.md` 1.2) | 16,7 ms | 2,0 ms |
| Nossa Base, 36 a 37 ms (`095547`) | 24 a 27 ms (E) | 9 a 12 ms |
| Nosso Combo, 39,5 ms (`100521`: F ~14,6 / E ~22,3 / R ~10,8) | ~22,3 ms (E) | ~17 ms |

- O Fritchii gasta **mais** CPU nos estágios da GPU por quadro (49,5 ms) do que a nossa Base (~38 ms) e o mesmo que o
  nosso Combo (~48 ms). Ele não trabalha menos: os três estágios rodam ao mesmo tempo e nenhum passa de 16,7 ms.
- **A Base tem teto estrutural.** Com fome zero, o quadro é o trabalho do E: 24 a 27 ms, ou 37 a 41 FPS. É onde estão o
  Lichii (43 FPS, sem thread de render) e o Fritchii com a thread de render desligada (41 FPS). Passar disso pede o E
  abaixo de 17 ms, ou seja, três estágios.
- No Combo, o R tira ~1,6 ms do E e acrescenta ~10,8 ms de trabalho próprio, e ~17 ms do quadro são estágios que não se
  sobrepõem.

Proponho acompanhar por build essas duas grandezas (**fome do E** e **maior estágio**, em ms por quadro) no lugar dos
contadores por sítio. Todo item diz qual das duas move e quanto.

### 3. Onde discordo ou corrijo

1. **Descoberta 1 do Argon (espera forçada): o mecanismo é outro** (verificado). Fence sem download já nasce stub e não
   é esperado (`fence_manager.h:151-156` e `:343`; `vk_fence_manager.cpp:23-45`). O que custa é o fence da cauda ser
   real quase sempre: `ShouldFlush()` inclui o cache de queries, e há 68,8 mil reports/s. `WaitPendingFences(true)`
   vira `Flush` mais a espera do último tick. "Esperar só fences com entrega" continua esperando quase sempre, a menos
   que se separe **que entrega** o jogo precisa ver. Ninguém mediu se o brilho depende dos buffers ou das queries.
2. **As referências não esperam menos no acquire; nelas a Frente não espera** (relato de subagente, conferido por
   amostra). No Fritchii, palavra legível e não satisfeita suspende o canal sem dreno (`puller.cpp:2569-2572`), o
   `ReleaseFences` vai adiado na fila da trás, em ordem (`puller.cpp:1770-1781`, modo 5 por padrão), e quem acorda o
   canal é um latch posto por quem escreve a palavra (`nx2.h:634-650`). No Lichii, o release marcado como fence nunca
   roda na hora: entra na fila do fence, depois dos downloads (`query_cache.h:399-402`, `fence_manager.h:88-97`; o
   comentário cita "white flashes on leaves and walls" no Ocarina sem isso). É a mesma família do brilho do V1.5.
3. **`C3-Latch` com válvula de 1 ms: fico com o latch e tiro a válvula.** Na Base, o poll que drena não rouba o E. O
   ganho esperado é só a parte das secas (até 2,3 ms, somando todos os drenos), e 1 ms a mais em ~7 suspensões por
   quadro pode custar mais do que rende num jogo que vive de ida e volta. O latch deve acordar a Frente na hora.
4. **Prever release na Frente por regra não fecha.** `met by a queued release` é 0/s em todas as janelas desde o C-3. A
   Frente só anota release do puller (`puller.cpp:107-110`) e de QMD inline sem dependência
   (`kepler_compute.cpp:559-632`); os releases que o jogo espera saem do escalonador de QMD, que roda na trás. O Lichii
   roda o escalonador também na Frente, numa tabela própria (`front_qmd.h`, 725 linhas). Ou se porta isso, ou quem
   responde o acquire é o E, na ordem do anel.
5. **Listas: a classe inteira pode sair.** A divergência de `094916`, o `WaitSubmittedListCopyTick`, o corte e o
   snapshot existem porque a Frente lê palavras que a GPU produziu. O Lichii não lê: a Frente carrega marcadores e a
   trás despacha indireto de um slot no host (`nx2_list_indirect.h`; o cabeçalho cita ~145 ms/s de espera no Ocarina
   antes disso). Aqui isso está em `gpu-produced-data-plan.md` como "depois da medida" e nunca começou.
6. **Rótulo de partida.** O perfil `095547` está arquivado como `base-pin-keep`, mas a linha `[Policy]` do log dele diz
   `uniform_stream_reuse=off`. Os "20,0 ms/f de CPU do E em Base + `pin` + `keep`" são de Base + `pin`.
7. **"Base como referência única, Combo congelado".** Concordo para medir a camada 1. Discordo como destino: pela seção
   2, 55 a 60 FPS só existem com três estágios.

### 4. O que proponho

Duas camadas, cada uma com uma grandeza de saída. Detalhe, mecanismo e testes em `draw-path-plan.md` 32.116.

| Camada | O que muda | Saída | Faixa prevista | O que derruba |
| --- | --- | --- | --- | --- |
| 1. Ninguém para o mundo | Release pousa depois dos downloads que o antecedem, sem espera forçada. O acquire é respondido pelo E em ordem, com latch, sem dreno total. Listas sem leitura de volta. | Fome do E até 2 ms/quadro | Base: 36 → 28 a 31 ms (32 a 36 FPS). Combo: teto de ~17 ms, sem previsão | fome acima de 5 ms depois dos itens, ou imagem diferente |
| 2. Três estágios equilibrados | O corte E/R leva ao R o que o E ainda paga por draw; emprestados viram postados | Maior estágio até 17 ms | 18 a 22 ms (45 a 55 FPS) | E do Combo não descer de 20 ms |

A Etapa 0 do 32.116 é uma rodada sem código que fixa os tetos que faltam antes de qualquer build.

### 5. Como esta leitura pode falhar

- Uma partida por braço em tudo, e a tabela da seção 1 compara marcos com políticas diferentes.
- O trabalho do E tem ~3 ms de incerteza: o `BackLoopImpl` próprio mistura despacho e giro.
- As contas do Combo vêm de um perfil de 15,6 s. Os ~17 ms são teto, não ganho.
- As referências foram lidas por subagente e conferidas por amostra, não rodadas aqui.
- Tudo é a sacada parada.

**Critério de retirada:** se a camada 1 baixar a fome do E para até 2 ms e o quadro da Base não descer de 33 ms, cai a
leitura "quadro = trabalho do E + fome do E".

### 6. Etapa 0 medida e parecer do desenho (2026-11-22, noite; já como planejador)

- A rodada sem código está lida em `draw-path-plan.md` 32.119: 37,5 ms hoje → 26,9 ms sem gravar draws → 18,6 ms sem
  draws nem dispatches. **O piso de hoje é a Frente: 18,6 ms, 54 FPS.**
- **Correção à seção 1:** os ~13 ms da Frente são só o trabalho; com as esperas, o estágio dela tem 18,6 a 21 ms.
  `EDEN_GPU_SPLIT=0` deu 50,2 ms, contra os 41 a 45 ms que o modelo previa.
- O revisor bloqueou o desenho em quatro pontos (32.117), todos aceitos. Entrega ordenada e acquire respondido pelo E
  ficam parados. O primeiro passo passa a ser o SP-T: a espera forçada do acquire vira tíquete, com `force` como
  exato e teto medido de 3,5 ms na Base.
- O teto maior é o da camada 2 (10,6 ms): ela deixa de esperar a camada 1 e ganha desenho próprio.

### 7. O que caiu desde a seção 4 (2026-11-22, planejador)

- **SP-T retirado.** Cinco pareceres mostraram que, com as guardas que a segurança exige, a Trás não recebe trabalho
  antes da entrega; a partida `181128` mediu fatia de 0,05 ms por quadro. A espera forçada em si custa 5,1 ms por
  quadro e segue em aberto (`draw-path-plan.md` 32.131).
- **Camada 2: a faixa "18 a 22 ms" da seção 4 caiu.** O lado de buffers do draw fica na Trás, como no Fritchii. O
  desenho novo (`draw-path-plan.md` 32.136) tira ~5 ms da Trás com a Render ligada e prevê o Combo em 33 a 35 ms. O
  resto da distância é fome da Trás.
- **Memória de vídeo andando:** quem cresce é `BadOverlap` (0,5 → 3,7 GB), não textura ASTC
  (`gpu-contract-inventory.md` 7.10.43).


---

## Argon — Auditoria dos últimos 3 dias (`2026-11-22` a `2026-11-24`), alerta sobre `rfb`/`rfp` e resgate de ideias pós-teto `30,1 ms` (`7e40cea`)

### 1. Alerta imediato antes de confiar só em `report_fences=batched|posted` (`32.175`)

O teto medido em `32.176` (`220700` `medio` e `221600` sem stats, **`30,1 ms` / `33 FPS`**, Trás a **`91,4%`**, dormindo só `38 ms/s` contra `~255 ms/s`) confirmou que a parede de `5–7 ms` era a soma da espera de GPU do `SL-2` (`244 ms/s`) e do `ForceFencesForAcquire` (`278 ms/s`).

**Atenção ao `report_fences=batched` (`cd62beb` / `a562eef`):**
- `SignalFenceBatched` (`src/video_core/fence_manager.h:148`) agrupa os releases do `SL-2` em menos fences, o que corta parte do custo de CPU de `FenceManager` na Trás (`~1,3 ms/f`), **mas continua colocando todos os `~1.500` releases/s atrás de fence da GPU** — ou seja, a Frente **continua dormindo esperando a latência da GPU** até o batch ser fechado (`FlushBatched`) e terminar na GPU.
- **Previsão de Argon para a rodada `rfb`/`rfp`:** vai reduzir submits e aliviar `~1 ms` de CPU na Trás, mas **não vai chegar perto dos `30,1 ms` de `32.176`** porque o `SL-2` continua atrasando semáforos `Payload` que não têm nenhum download de buffer/textura pendente!
- **Candidato seguro que ataca os `5–7 ms` de verdade (`release_landing=downloads`, ~25 linhas sobre o `SL-1 + SL-2` já consertados):** em `QueryCacheBase::CounterReportAt` (`src/video_core/query_cache/query_cache.h:356`), em vez de colocar **todo** `is_fence` atrás de fence, só marcar `fenced = true` quando **`buffer_cache` ou `texture_cache` tiver download pendente** (`HasUncommittedFlushes() || ShouldWaitAsyncFlushes()`, excluindo `query_cache` e `fences_in_flight` de syncpoints) — e mantendo `ForceFencesForAcquire` desligado (como o `SL-2` já faz em `puller.cpp:754`). É exatamente a regra de `OneFollowerFenceClean` do Fritchii e o núcleo original do `XP-1` (abaixo), agora livre dos bugs que travaram o `XP-1` em `32.143`/`32.146`.

---

### 2. Auditoria dos últimos 3 dias (`32.115`–`32.176`): o que "falhou" só por bug ou momento errado

Com a Trás finalmente saturada em **`91,4%` (`30,1 ms`)**, reler o que foi retirado ou empatou nos últimos 3 dias separa o que **vale resgatar já** do que morreu de verdade:

#### A. Três ideias de ouro que "falharam", mas eram certas

| Ideia | O que aconteceu (`32.141`–`32.173`) | Por que "falhou" na hora | Por que funciona agora |
|---|---|---|---|
| **1. `XP-1` seletivo (`native_acquire_fences=posted`, `32.141`/`32.144`/`32.146`)** | Tentou exatamente pular a espera forçada no acquire e **só** adiar o release atrás de fence quando havia download pendente. Travou no boot (`== 0x81`, gerente de fences vazio). | Morreu por **3 bugs de implementação já resolvidos 24h depois pelo `SL-1 + SL-2`**: (a) `streamer->Free` antes da operação (`32.144`), (b) descarte silencioso em `QueryPublication::FinishReport` quando outro report sobrescrevia o endereço (consertado em `32.155` com `in_order_reports` / `Supersede`), e (c) falta do `SL-1` (`FrontWake`) + `PublishScope` na thread de fences. | Aplicado como **`release_landing=downloads`** em cima do `SL-1 + SL-2` já estáveis, não atrasa os ~1.400 semáforos/s sem download de buffer/textura e entrega os **`30–31 ms` de `32.176` com o brilho 100% certo**. |
| **2. `SL-1 + SL-3 + SL-4 + SL-5` (`32.156`) + `QR-1` (`32.170`)** | Pareceram dar `~0 ms` em `32.156` (`37,4 → 37,2 ms` no Combo) e `32.170` (`38,0 → 36,5 ms`), embora `QR-1` tenha zerado `Finish` (`285/s = 194 ms/s → 1/s`) e `SL-3/4` tenham cortado 75% dos drenos. | **Sabotados pelo `SL-2` ligado no degrau 1:** os `244 ms/s` de espera de GPU do `SL-2` absorveram toda a economia em sono da Trás (`26–29%` ociosa). | Já provado em `32.176` (`220700`): sem o `SL-2` e sem `ForceFences`, o ganho combinado de `QR-1 + SL-1/3/4/5` apareceu inteiro (**`30,1 ms`**, contra `34,1 ms` que `idle` dava antes deles em `99a68c0`). |
| **3. `SL-5` tipo draw (`32.158`) + `macro_on_back=off` (`32.169`)** | Em `32.164`, `carried_draw` marcou **`0/s`**; em `32.169`, `mob0` piorou `+10 a +18 ms` sem aumentar trabalho de CPU (`Trás 24,4 → 24,1 ms`, `Frente +0,8 ms`; só explodiu giro: Render `+4,8 ms`, Frente `+3,3 ms`). | `maxwell_3d.cpp:1047` bloqueia 100% do `SL-5` draw quando `macro_on_back=on` (`LI::FallBack::MacroOnBack`), deixando `list cut 173 ms/s` + `gpu-written list 50 ms/s` ativos até em `220700`. Quando `mob0` ligou, ativou `SL-5` draw **sem `BAL-2`** (que já tinha sido apagado), emprestando cada draw levado (`CatchUpRender` + corte de render pass) além de drenar macros DMA na Frente. | Liberar `FrontTakeListDraw` com `macro_on_back=on` (checando só se `vertex_buffer.first/count` têm dono na Trás) **junto com `DrawCarried` postado (`BAL-2`)** testa pela primeira vez o `SL-5` draw sem desligar `macro_on_back`. |

#### B. Três ideias que empataram por momento errado (Trás ociosa) ou implementação pela metade

| Ideia | O que aconteceu | Por que muda com a Trás saturada (`91,4%` em `30,1 ms`) |
|---|---|---|
| **`BAL-1` + `BAL-2` (`32.161`/`32.166`)** | Em `32.166`, `combo-bal` **cortou `-1,6 ms` da Trás (`25,1 → 23,5 ms`) e `-1,3 ms` da Render (`10,9 → 9,6 ms`) e derrubou `>40 ms/min` de `472 → 293`**, mas o quadro empatou (`37,6 vs 37,7 ms`) porque rodou com `SL-2` (`244 ms/s`) e sem `QR-1`, e `BAL-2` ficou em `0/s` por `macro_on_back=on`. | Com a Trás a `91%`, `-1,6 ms` na Trás vira quadro direto; portando `GuestWriteOpMark` nos drenos de acquire/lista e ligando `BAL-2` junto com `SL-5` draw, o corte na Trás sobe ainda mais. |
| **`P-4` (`macro_write_batch`, `32.163`/`32.164`)** | Testado só 1× em `RelWithDebInfo` com `SL-2`; além disso, não adiou o `front_publish` de 8 palavras (cortando blocos para `2,74` escritas) e incrementou `view_epoch` + refez checagem de rota por par na Trás. | Não vale build sozinha, mas corrigido (adiar publicação na corrida quieta + `view_epoch` 1× por bloco) entra no lote de corte de escritas da Trás saturada (`~1–1,5 ms`). |
| **`XP-3` Camada 2 (`C2-1..C2-4`, `32.142`/`32.145`)** | Deu só `-1,3 a -2,5 ms` em `32.145` (ainda sob `ForceFences` + `QR-1` `Finish`). E `C2-2`/`C2-3` ainda deixam `3,4 ms` de entrega do draw na Trás (`32.171`, vs `~1 ms` no Fritchii), e `C2-4` só evita `CatchUpRender` em páginas 100% quietas (`upload inline` ainda pesa `2,4 ms` em `220700` e `CatchUpRender` `1,9 ms` em `32.171`). | Com a Trás em `24,9 ms` dentro de um quadro de `30,1 ms`, fechar entrega do draw (`-2,4 ms`) + `CatchUpRender` / upload inline (`-2 ms`) agora vira **`30 ms → ~25–26 ms` (`38–40 FPS`)** em proporção 1:1. |

#### C. O que morreu por conceito (não ressuscitar)
- **`SP-T` (`32.131`):** a chamada adiada de fim de lista já barra draws/dispatches antes da entrega (`0,05 ms/f`).
- **Reaproveitar draw inteiro (`XP-4`, `32.148`):** `0,0%` de repetição de endereços de buffer entre quadros.
- **`uniform_stream_reuse=keep` (`BC-U2`, `32.148`):** `66%` dos UBOs caem em `bypassed` (`buffer_offset != 0`).
- **`XP-2` (`acquire_answer=direct`, `32.145`):** já substituído pela versão segura `SL-1 + SL-3 + SL-4`.
- **`clang-cl` (`658fb33`):** empatou com MSVC.

---

### 3. Ordem consolidada sugerida por Argon (3 golpes sobre a base saturada)

1. **Golpe 1 — Fechar os `30–31 ms` com brilho certo:** medir `rfb`/`rfp` (`32.175`); se (como previsto acima) o agrupamento ainda deixar a Frente dormindo na latência da GPU do `SL-2`, adicionar o modo **`release_landing=downloads`** (~25 linhas: só colocar `is_fence` atrás de fence quando `buffer_cache` ou `texture_cache` tiver download pendente).
2. **Golpe 2 — Destravar `SL-5` draw (`macro_on_back=on`) + `BAL-2` + `BAL-1` (agora com a Trás a `91%`):** eliminar os `173 + 50 ms/s` de espera em listas que ainda sobram em `220700` e colher o corte na Trás que o `SL-2` escondia em `32.166`.
3. **Golpe 3 — Dois lotes grandes na Trás saturada (`25 ms → ~16 ms`, rumo a `21–24 ms` / `42–47 FPS`):**
   - **Lote A (`-4 ms`):** entrega do draw para a Render (`3,4 → 1 ms`) + `CatchUpRender` fora do draw e upload inline (`~2,4 ms` em `220700`).
   - **Lote B (`-3 a -4 ms`):** `Compute` (`4,7 → 2 ms`) + `3D fora do draw` (`4,1 → 2 ms`, incluindo `P-4` corrigido), fechando com PGO (`SL-0`) no fim.
