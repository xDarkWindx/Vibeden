# Ocarina na sacada — plano compartilhado para revisão

**Decisão proposta em 22/11/2026.** Usar a Base como referência, reproduzir a primeira divergência da lista de comandos e medir quanto da espera da Frente atrasa a apresentação de um quadro. Uma otimização de listas só passa para implementação depois dessas duas respostas. O ganho de 3–4 FPS relatado pelo jogador merece ser preservado. A pergunta aberta é qual mudança ainda consegue melhorar a cauda da sacada sem alterar os comandos que o jogo executa.

Build Windows estudada: `99a68c0626`. Revisão dos documentos e fontes: `91f2195e`. F é a Frente que lê comandos do guest, E é a Engine que os processa, R é a thread opcional de renderização. VulkanWorker envia trabalho ao driver. O intervalo entre duas apresentações é a unidade de resultado para o jogador. [Rodada Windows com logs, CSV, perfis e capturas](docs/logs/2026-11-22-blocos1-4-99a68c0/)

## Por que os planos anteriores erraram a previsão

| Documento | O que resistiu à medição | Onde a previsão quebrou |
| --- | --- | --- |
| [ConversaDefinitiva.md](ConversaDefinitiva.md), rodadas 5–15 | Comparar a mesma cena e desligar R na referência foi decisivo. Com `ONEF=0` o Fritchii ainda fazia 41 FPS, com Back em 23,0 ms, contra 32,6 ms na Base Vibeden com pin daquela rodada. | A divisão entre E e R foi declarada suficiente antes desse controle. Patches de ritmo/resolução, compilador e políticas também variavam. A rodada 14 retirou até o mecanismo proposto para a regressão de BC-U1: o suposto swap de 12 KiB movia ponteiros e metadados. As retiradas nas rodadas 13–15 são parte da conclusão. Os 55 FPS da capa ficaram como referência externa sem orçamento causal validado. |
| [critical-path-study.md](docs/critical-path-study.md), §§3.2, 4 e 6 | Localizou esperas de E por R, excesso de pacotes e fallback de leitura de listas. A queda posterior de Park confirma que parte desse trabalho era removível. | A “equação exata” e o grafo projetaram 31–34, 42–48 e finalmente 55–60 FPS a partir de médias de threads. Faltava identificar qual intervalo atrasava o próximo quadro e quanto seria recuperado após mover a espera. C3-E4 orçou ganhos de republicar Report3D e reativar a válvula monotônica de GEQUAL mesmo com ambos já presentes. Muitos polls eram EQUAL, com semântica diferente em reset e inicialização. |
| [draw-path-plan.md](docs/draw-path-plan.md), §32.115 | Em `095246`, Park de E caiu de cerca de 6,43 para 1,9 ms/quadro ante a rodada antiga. Mesh emprestado e anel cheio chegaram a zero na janela. Na sacada estática caiu o fallback por escrita CPU. | Os blocos melhoraram os seus contadores enquanto F ainda drenava E e esperava cópias. DP0 já apontava pouca repetição do draw inteiro. O acerto de um subconjunto de texturas não media o custo recuperável no quadro inteiro. O §32.115 repetiu o salto de inferência ao escrever “uma vez por quadro” a partir de uma seleção de 9,2612 ms. |

**Resultado observado.** Nos overlays sem estatísticas, Base + pin + keep deu 28 FPS, média de 36,1 ms, 1% low de 24,2 FPS e 14,8 quadros acima de 40 ms/min. O Combo com pin e stale deu 26 FPS, média de 39,5 ms, 1% low de 21,3 e 368,1 acima de 40 ms/min. A Base antiga com pin estava em torno de 43 ms. Há progresso entre configurações completas. A contribuição isolada de R, keep e cada bloco continua aberta. O ensaio `100032` (~18 FPS) ativou `EDEN_TEXTURE_TABLE_STATS=1` e desviou draws para `LendReason::Diagnostic`. Excluí-lo do A/B de velocidade. Os 99,7% de reuso de arrays no FE pertencem a outro jogo e a outra métrica.

## O que as capturas demonstram

Por volta de 3,57 s, as pilhas de desbloqueio identificam relações entre threads do host. Cada linha abaixo descreve um evento. Os IDs só identificam threads naquela captura.

| Espera selecionada | O que encerrou a espera ou o que falta identificar |
| --- | --- |
| F 18112, 6,7482 ms em uma seleção e 9,2612 ms na captura arquivada, em `ProcessGpuWrittenEntry → TakeGpuWrittenListSnapshot → ServeListPagesFromCopies → WaitSubmittedListCopyTick → MasterSemaphore::Wait` | Há recorrência e a duração varia. Falta o tick e a entrada que dependia dele. |
| E 13908, 9,2842 ms em `BackLoopImpl` | F 18112 acordou E. Depois E acordou R 26496, cuja espera em `Channel<64>::Loop` durou 9,558 ms. |
| VulkanWorker 25116 aguardava trabalho | E 13908 o acordou via `Flush → SubmitExecution → DispatchWork`. Essa pilha identifica a publicação de trabalho. Falta ligar esse submit à cópia esperada por F. |
| FenceManager 28936, 10,1939 ms em `WaitFence → Scheduler::Wait → MasterSemaphore::Wait` | Mesma função de espera que F. O identificador do tick não aparece na imagem. |
| Core 25712, 11,3816 ms em `PhysicalCore::Idle` | Foi acordado por 26196. Sua ligação causal com a fila gráfica segue em aberto. |

As durações sobrepostas contam uma só vez no relógio do jogador. Uma checagem independente da frequência vem do resumo por thread: F acumulou cerca de 1,45 s em E/S nos 10,56 s. Mesmo atribuindo toda essa E/S à cópia, cabem no máximo 156 eventos de pelo menos 9,2612 ms. A 26 FPS seriam cerca de 275 quadros. Essa conta admite esperas mais curtas e não associa uma única espera a um present. O arquivo bruto do CvTrace e os IDs de quadro/tick não constam da pasta arquivada. A configuração selecionada na barra do Visual Studio também não identifica o binário gravado. [Resumo por thread](docs/logs/2026-11-22-blocos1-4-99a68c0/anexo-cvtrace-resumo-threads.csv)

## Rodada proposta e decisões

1. **Correção das listas — primeiro reproduzir a transição.** Repetir o mesmo save e percurso que atravessou 80–100 s em `094916`, com `gpu_list_reads=verify`, em `824fb44e` e `99a68c06`. Registrar primeira entrada, endereço, offset, cut, produtor, gerações de mapeamento/escrita e bytes. No log novo, em 86,448675 s, em `0x2a77492020`, o primeiro byte era `2a` no snapshot anterior do cut e `00` na leitura drenada. O verificador executou os bytes drenados. As 22 mensagens limitadas por taxa registram pelo menos 1.024 entradas divergentes. Determinar que escrita ocorreu entre os dois instantes e qual versão o guest devia observar. A releitura exata posterior também pode incluir escrita posterior ao cut. Se a base antiga reproduzir, retirar a atribuição exclusiva a LW-2b. Se só a nova reproduzir, isolar `4850e0a7` com ambos os lados do commit. Uma sonda experimental que refaz o snapshot após a leitura pode distinguir snapshot reutilizado de cópia ainda divergente, mas altera o timing. Uma execução sem reproduzir é inconclusiva. Para aceitar correção, reproduzir antes, obter zero divergências depois no mesmo trecho em Base e Combo, exercitar Bananza e mostrar um teste que falha ao reintroduzir o defeito. Até lá, usar `gpu_written_lists=cut,gpu_list_reads=entry` como controle conservador de desempenho.
2. **Medida para o jogador — uma variável por par.** Mesma máquina, binário Release, save, câmera, aquecimento, cache e configuração efetiva anexada. Base com pin, listas no controle, macro query exata e reuso uniforme off. Alternar apenas R em ordem A–B–B–A. Depois testar off/keep na Base. Medir stale separadamente se o Combo justificar. Coletar pelo menos 1.000 frames jogados por passagem, usar a mesma delimitação de cena, guardar CSV PresentMon, log e imagem. Reportar por passagem média e p95 em ms, 1% low, quadros >40 ms/min e dispersão A/A. Medir FPS com os diagnósticos desligados. Capturas de atribuição usam outro par, com instrumentação idêntica. Avançar quando o efeito superar a variação entre repetições, se repetir nos dois sentidos e preservar imagem/comandos. Meta de jogabilidade do projeto: 1% low ≥25 FPS e quedas >40 ms/min perto de zero. [Método do projeto](docs/measurement.md)
3. **Custo das cópias — decidir antes de desenhar o patch.** Na fonte atual, o snapshot percorre páginas de listas registradas e espera ticks distintos sob o mutex do cache após drenar E. Um tick aceito como submetido pelo cache significa que o lote já foi fechado para o scheduler. O worker ainda pode ter o envio Vulkan pela frente. Correlacionar em buffer de eventos amostrados: cut/entrada e intervalo pedido, páginas cobertas, quais delas deram origem ao tick, fechamento do lote, chamada real a `vkQueueSubmit*`, início/fim da espera de F, conclusão observada e present associado. Reusar os contadores disponíveis e medir a interferência da sonda. Calcular frequência, p50/p95 e união dos intervalos por quadro, incluindo quadros sem espera. Medir Base e Combo separadamente, sobretudo nos quadros >40 ms. [Snapshot](src/video_core/buffer_cache/buffer_cache.h) · [Espera do tick](src/video_core/renderer_vulkan/vk_buffer_cache.cpp) · [Envio pelo worker](src/video_core/renderer_vulkan/vk_scheduler.cpp)
4. **Escolher uma intervenção conforme o resultado.** Se predominarem ticks de páginas alheias à entrada, testar cobertura limitada à faixa pedida com validade explícita por página e fallback exato para entradas seguintes, escritas e remapeamentos. Se a página for necessária e o atraso anteceder o submit, testar antecipar a entrega da cópia ao worker. Se vier após o submit, medir a fila e a posição da cópia antes de mudar sincronização. Soltar o mutex sozinho ainda deixa F dependente dos bytes. Preservar a suspensão de acquire por canal no Puller e a retomada pelo scheduler. Um E global bloqueado em EQUAL pode impedir o próprio produtor de avançar. Se a espera explicar pouco da cauda ou apenas migrar, encerrar essa frente. Voltar aos perfis da Base e escolher um sítio entre `ConfigureSplitImpl` e `KeplerCompute` cuja execução coincida com quadros atrasados. Testar um único delta contra a mesma Base.

## Como este plano também pode falhar

Meu erro mais provável é escolher o roxo por ser a pilha mais legível. O custo médio **sob o lock**, na janela de log 54–74 s, dá uma noção da escala: `095246` ≈81 ms/s ÷ 23,6 FPS ≈3,4 ms/quadro no Combo; `095412` ≈24 ms/s ÷ 26,6 FPS ≈0,9 ms/quadro na Base. Esses braços têm políticas distintas. Nem todo esse tempo chega ao present. Uma correção que eliminasse a espera inteira poderia render pouco na configuração que o jogador já usa. Também posso diagnosticar como corrupção uma diferença temporal legítima, ou alterar a ordem das threads só de instrumentá-las. O controle por cut, o A/A e o par com diagnóstico desligado existem para expor esses erros.

**Critério de retirada.** Se o contador cair e a cauda não superar a variação A/A, registrar “efeito local, ganho de jogabilidade não demonstrado” e encerrar a hipótese para essa cena. Se a cobertura do percurso ou a correlação com presents for insuficiente, registrar “inconclusivo” e explicitar o dado ausente. Nenhum desses resultados sustenta uma nova previsão de FPS.

## Para a revisão compartilhada

| Quem revisa | Pergunta a responder | Evidência a devolver |
| --- | --- | --- |
| Revisor de coerência | Qual versão dos bytes deveria ser executada na primeira entrada divergente? | SHA, cut, ordem das escritas e menor caso que distingue as explicações. |
| Revisor de Vulkan | A entrada precisava deste tick? O submit ocorreu antes ou depois do início da espera? | Uma linha temporal completa de um quadro lento e uma de controle. |
| Responsável pela medição Windows | A mudança adianta o present da Base e melhora a cauda fora do ruído? | Políticas efetivas, janelas, CSV por braço, repetições e comparação visual. |
| Planejador | Qual hipótese caiu e qual decisão isso muda? | Atualizar o item correspondente com resultado, fonte e próxima decisão. Uma objeção reproduzível pode mudar a ordem. |

**Primeira contribuição solicitada:** conferir a semântica do cut de `094916` no código e contestar ou confirmar a leitura da primeira divergência. Em paralelo, os revisores podem auditar os pares já arquivados. A execução do jogo e a validação de ganho permanecem pendentes no Windows.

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

## Revisão geral: o gargalo medido e o plano (sessão de revisão geral, 2026-11-22)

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

## Abertura a 48–60 FPS — primeira captura na Base

O jogador observa a oscilação desde antes dos blocos recentes. Em `382d5611a8`, a Frente já drenava a Engine ao ler listas escritas pela GPU, e o snapshot podia chamar `DownloadMemory` e `Finish`. A mudança `a9bcbbd4` introduziu a espera pela cópia do produtor. Um segundo candidato é o acquire de semáforo. As medidas de ambos na sacada servem para escolher as pilhas a procurar. Falta medir o custo de cada um na abertura.

1. **Windows, build Release atual com símbolos correspondentes.** Reutilizar a Base + pin + keep já medida, R desligada, limite e VSync habituais, sem stats extras. Registrar SHA, políticas efetivas e modo de apresentação. Rodar a abertura sem pular. Na primeira passagem guardar o CSV de frametimes e anotar o marco visual da queda e o tempo desde o primeiro plano da abertura. Fechar o jogo normalmente para gravar o CSV.
2. **Segunda passagem, mesma Base e cache preservado.** Iniciar o Concurrency Visualizer antes do marco, idealmente com 5 s de antecedência, e continuar pelo menos 5 s após a recuperação. Se a queda for logo no início, começar a coleta antes da abertura. Guardar a sessão bruta, os símbolos da build, log, arquivo .info e CSV dessa execução. Anotar um marco comum com horário nas duas linhas do tempo. Para atribuir um quadro individual, alinhar por eventos de apresentação com o mesmo relógio ou marcador identificável nas duas fontes. Se houver apenas um marco visual, limitar a conclusão ao trecho. O comando do roteiro Windows `vibeden.ps1 logs -Pack` reúne logs e CSV das sessões salvas. Guardar a sessão do Visualizador separadamente. [Roteiro Windows](tools/windows/README.md)
3. **Revisor, trabalhar nos dados da mesma execução.** Selecionar a primeira sequência de presents com intervalos próximos de 20–21 ms e um trecho vizinho a aproximadamente 16,7 ms. Se houver apenas um quadro longo seguido de quadros regulares, examinar esse quadro. Comparar quem produziu o último trabalho antes de cada present, a pilha da espera e a pilha de desbloqueio. Anotar se a captura reproduziu a queda da primeira passagem. Se a espera aparecer só com o profiler, repetir uma passagem sem ele antes de atribuir causa.
4. **Decisão para o próximo delta.** Se F atrasar o envio em `ProcessGpuWrittenEntry`, ligar faixa da entrada e tick à cópia. Se F estiver em `CanResumeNativeAcquire`, identificar o canal, endereço, condição e produtor que satisfaz o acquire, incluindo se E tinha trabalho executável durante a pausa. Se F e E entregarem a tempo, seguir o submit até GPU, present e pacing. Se a primeira passagem isoladamente cair no mesmo corte, procurar criação de pipeline ou upload e repetir com o cache aquecido. Entrega do revisor: uma linha temporal lenta e uma regular, cada qual com intervalo, thread, pilha e evento que liberou o avanço. Implementar somente quando essa diferença apontar um mecanismo testável.
