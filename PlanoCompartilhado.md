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

## Revisão geral e plano de ganhos grandes (sessão de revisão, 2026-11-22, sobre `000511a7`)

Pedido do usuário: ganho grande, não 0,1 FPS. Esta seção não discute a espera de 0,9 ms da cópia de listas. Ela
pergunta onde estão 5 ms ou mais e por que dois planos seguidos prometeram 40–60 FPS e entregaram 23 e 28.

### 1. O que a semana entregou (sacada parada, sem stats salvo indicação)

| Build | Base (+`pin` quando indicado) | Combo (`render_thread=on`) | Previsão feita antes |
| --- | --- | --- | --- |
| `970b780` (15/11) | 22 FPS, 45,7 ms | — | — |
| `382d561` (19/11) | 23 FPS, 43,7 ms | 22 FPS, 45,1 ms | ConversaDefinitiva: 50–55 FPS com os Blocos 1–4 |
| `46b9b80` (20/11) | 24,06 FPS, 41,6 ms (`pin`) | 25 FPS | Rodada 14: Lote 3 leva a Base a 35–40 FPS |
| `824fb44` (21/11) | 23–24 FPS, 43,0 ms (`pin`) | 20 FPS, 49,0 ms | critical-path-study: Base 31–34 FPS após o Gargalo 1; Combo 42–48 após o 3; 55–60 no fim |
| `99a68c0` (22/11) | **28 FPS, 36,1 ms** (`pin`+`keep`) | **26 FPS, 39,5 ms** | — |

Saldo: +6 FPS na Base em 7 dias, quase todo no último dia. Entre `824fb44` e `99a68c0` entraram 23 commits de código
(+5,5 mil linhas) e +12,7 mil linhas de docs.

**Atribuição que faltava (medido, uma partida por braço).** As duas partidas Base+`pin` com stats têm a mesma cena
(2.902 contra 2.882 draws/quadro) e `uniform_stream_reuse=off` nas duas (conferido nos `.info`). O `keep` não explica
o ganho:

| Partida | Quadro | E ocupado | E ocioso | µs/draw | Frente esperando o E |
| --- | ---: | ---: | ---: | ---: | ---: |
| `103726` (`824fb44`, stats `basic`, 63–83 s) | 44,3 ms | 33,4 ms | 10,9 ms | 11,50 | 15,3 ms |
| `095412` (`99a68c0`, stats `medium` + texturas, 47–67 s) | **37,5 ms** | **29,2 ms** | **8,2 ms** | **10,14** | 16,1 ms |

Na Base, **o quadro é a linha do tempo do E**: ocupado mais ocioso, 29,2 + 8,2 = 37,4 ms. O ganho de 6,8 ms veio de
duas fontes. O trabalho do E por draw caiu 4,2 ms, por TC-M1, QC-1 e o que mais toca o draw na Base, sem atribuição
individual. A ociosidade do E caiu 2,7 ms, porque a frente publica mais rápido depois de cada dreno: FM-1 e LW-2b. Os
Blocos 1–2 só agem com `render_thread=on` e não explicam nada disso. A partida nova tinha mais instrumentação ligada,
então o ganho não vem de stats.

**O dado que já limitava as previsões (medido em 16/11, `6d70cdc`, `diag_skip`):**

| Partida | Quadro | E ocupado | E ocioso | Draws/quadro |
| --- | ---: | ---: | ---: | ---: |
| padrão (`091353`) | 44,7 ms | 30,8 ms | 13,9 ms | 2.884 |
| sem gravar draws (`091719`) | 29,1 ms | 15,4 ms | **13,7 ms** | 2.168 |
| sem draws nem dispatches (`091532`) | **19,5 ms** | 11,4 ms | 8,1 ms | 1.929 |

Duas leituras. (1) Com draws de custo zero, o quadro era 29,1 ms. Sem draws nem dispatches, 19,5 ms: **51 FPS era o
teto deste pipeline em 16/11**, mesmo com preparo de draw de graça. (2) A ociosidade do E não muda quando o E fica
leve (13,9 → 13,7 ms). Ela é ditada pela frente e pelos drenos, não pelo E. O `diag_skip` muda a carga: zera queries e
corta 25–33% dos draws. Os números são tetos, não previsões.

### 2. Por que o ConversaDefinitiva.md falhou

1. **Conta aditiva.** O alvo do Fritchii é legítimo: ele prova que a máquina faz 41–55 FPS nesta cena (seção 7). O
   erro foi tentar fechar a distância somando porcentagens de cortes de trabalho, tiradas de perfis de builds
   diferentes. O teto de 16/11 acima, citado na própria conversa pelo Argon, dizia que cortar draw não chega lá.
2. **Debate em vez de experimento.** Foram 15 rodadas e três "acordos fechados". A leitura virou a cada medida: GPU,
   depois CPU, depois a trás. Nenhuma previsão saiu com o critério que a derrubaria antes da build.
3. **Escolheu o pequeno e adiou o largo.** BC-U1, LW-2, G1, I2 e BC-S1 valiam 0,5–2,8 ms cada. As duas alavancas
   largas que ela mesma nomeou ficaram para depois: o compilador (Bloco 4; o PGO está pronto em `tools/windows/` e
   nunca foi compilado) e a forma do pipeline.
   **Resultado:** BC-U1 regrediu +1,90 ms. A Base foi de 24,06 (`46b9b80`) a 23–24 FPS (`824fb44`): ganho zero.

### 3. Por que o critical-path-study.md falhou

1. **Tese errada para a Base.** O estudo diz que "cortar trabalho de uma thread não reduz o quadro". Na Base o E fica
   75–78% ocupado e o quadro é a linha do tempo dele. O corte de 1,36 µs/draw moveu o quadro na hora (seção 1).
2. **A "equação exata" é uma identidade.** Ela descreve a linha do tempo do E, não o caminho crítico. O estudo apagou
   esperas da soma como se sumissem sem que o outro lado ficasse mais rápido. O teto de 16/11 já mostrava que a
   ociosidade do E não depende do E.
3. **Metade da obra num modo fora do padrão.** Os Blocos 1–2 atacaram só o Combo (`render_thread`, padrão `off`). O
   Park caiu de 6,43 para 1,9 ms, mas o Combo continua 2,4 ms atrás da Base. Previsto: 42–48 FPS. Medido: 26.
4. **Violou a própria regra do `plan.md`.** A regra diz que corte abaixo de 3 ms/quadro não se inicia. Os quatro
   blocos eram feixes de itens de 0,5–3,5 ms, cada um com desenho de contrato, revisões e micro-deltas: as seções
   32.60–32.114, cerca de 55 em ~20 horas.
5. **Quatro blocos numa build só.** Deu +5 FPS sem atribuição. O Gargalo 1, único previsto para a Base (−6 a −9 ms),
   perdeu o C3-E4 no desenho porque ele já existia. O LW-2b está sob suspeita no `094916`. Os 28 FPS vieram de outros
   itens.

O plano da manhã, no topo deste arquivo, tem método melhor e alvo pequeno. Na Base, a espera da cópia de listas sob o
lock é 0,8–0,9 ms/quadro, e as listas inteiras ficam em ~3 ms (auditoria do planejador acima).

### 4. Onde estão os ganhos grandes (Base, hoje)

| Alavanca | Teto | Evidência | Custo |
| --- | --- | --- | --- |
| **A. Compilador:** PGO MSVC, depois `clang-cl` | não medido; age em todo o código nativo, todas as threads e todos os jogos | PGO pronto (`tools/windows/README.md`, "PGO build"), nunca compilado; `clang-cl` documentado (`docs/Build.md`, opção D); Fritchii usa Clang 22 | uma sessão no Windows, sem desenho |
| **B. Frente adiante do E:** acabar com a ociosidade do E nos drenos (3.213/s) | **≤ 8,2 ms/quadro** (E ocioso, `095412`) | a ociosidade não cai com o E mais leve (16/11): quem manda é a frente | contrato: acquire respondido sem dreno sob política, com `verify`; depois a lista escrita pela GPU sem a ida e volta pela CPU |
| **C. E fino:** o E só decodifica e fotografa o estado; preparo e gravação vão para workers | **~13 ms/quadro** (`ProcessDraw` 13,39 ms no perfil sem stats, `SimpleStorageSpec` 7,80; planejador, 32.115, não reconferido) | o corte por draw moveu o quadro 1:1 | contrato grande; o `render_thread` atual é o caso de um worker com metade do trabalho e 10,75 ms de imposto |
| **D. Piso do E fora de draws e dispatches** | ~11 ms em 16/11 | `091532` | anel e métodos (os `RING_PAIRS`, `MACRO_SINK` e `COMPUTE_SINK` que o Fritchii liga por padrão) |

Contas. Média de 30 FPS (33,3 ms) pede ~3 ms: A sozinho pode bastar. Os 60 FPS (16,7 ms) pedem ~19 ms: só B mais C
juntos, com D medido. Isso muda a forma do pipeline: a frente corre sem drenar, o E fica fino e o preparo roda em
paralelo, que são os princípios do `architecture-plan.md` (snapshots imutáveis, jobs). Nenhuma soma de cortes de
1–3 ms chega lá.

### 5. Plano

0. **Mapa de tetos, sem código, uma sessão no Windows.** Build `99a68c0`, Base+`pin`, sem stats, ≥1.000 quadros por
   partida, sacada e **andando** no percurso de 17/11. A meta é o trecho jogado, e o `perf-ledger.md` já lista "medir
   o Ocarina parado" como erro. Partidas: padrão (A, B, B, A para ter o ruído A/A), `diag_skip=draws`,
   `diag_skip=draws-dispatches` e `gpu_written_lists=off` (só teto: imagem errada). Depois, as mesmas com stats só
   para a repartição. Sai daqui o tamanho real de B, C e D hoje.
1. **Compilador, na mesma sessão.** PGO MSVC nos três passos de `tools/windows/`, sobre `99a68c0`, contra o mesmo
   commit sem PGO. Depois um build `clang-cl` Release; o que não compilar vai ao codador como trabalho mecânico. Entra
   como padrão se ganhar ≥5% na Base e no FE.
2. **B primeiro, com desenho aberto já, sem esperar o Passo 0** (seção 7: é ele que explica a distância para o
   Fritchii). C vem depois, se o Passo 0 der teto de draws acima de 8 ms. Um desenho, uma rodada de revisão, previsão
   em faixa e critério de derrubada escritos antes do código. Restrições que já custaram caro e continuam valendo: nada de espera bloqueante de `AcquireEqual` no anel
   global do E (`Lote1-B1` travou o boot); acquire por canal no `Puller`.
3. **O `094916` roda em paralelo.** Ele barra só o que mexe em listas (a parte de B). Não barra os Passos 0, 1 e C.

**Regras desta frente, que são o conserto do processo:**
- Item sem teto medido de ≥5 ms/quadro na Base não começa. É a regra do `plan.md`, endurecida, porque a de 3 ms foi
  ignorada.
- Antes da build: faixa prevista e o que a derruba. Depois: a linha "previsto X, medido Y" no doc do item.
- Uma variável por par. FPS da Base sem stats; stats só para repartição. Andando entra em toda rodada.
- Micro-delta de revisão só para defeito real. O que for menor que 5 ms não ganha rodada.

### 6. Por que eu também vou falhar

1. **Mesmos olhos.** Não rodo o jogo. Minha atribuição é uma partida por braço, com níveis de stats diferentes, e um
   perfil que não reconferi.
2. **B e C são exatamente o tipo de item que vira 30 seções de revisão.** Se o processo não mudar, chegam em uma
   semana, picados. E o imposto da divisão pode comer o ganho de novo: o `render_thread` rende +14 FPS no Fritchii e
   −2 aqui.
3. **O teto do `diag_skip` superestima**, porque muda queries e corta draws.
4. **O compilador pode render pouco.** O núcleo da CPU do jogo é JIT, e Clang contra MSVC não tem ganho garantido.
5. **Os 60 FPS podem não caber nesta forma de HLE.** Lista escrita pela GPU mais acquire obrigam a ida e volta
   frente, E, GPU. Se o Passo 0 der ≥17 ms com draws e dispatches pulados, digo que 60 está fora de alcance sem mudar a
   forma, em vez de prometer.

**Critério de retirada:** se os Passos 0 e 1 não mostrarem juntos ≥5 ms de espaço ou ganho na Base, este plano caiu,
e a retirada vai para cá. Se aceito, a atribuição da seção 1 ganha linha em `docs/findings.md` e a ordem desce para o
`plan.md`.

| Para quem | Pergunta | Devolver |
| --- | --- | --- |
| Usuário (Windows) | Passos 0 e 1 | CSV, log e print por partida, com a política no overlay |
| Planejador | A atribuição da seção 1 e o teto de 16/11 derrubam a ordem atual (Etapas 3–4 do 32.115)? | nova ordem no `plan.md`, ou a contra-evidência |
| Revisor | B e C cabem nas regras (relaxado sob política, `verify`, exato selecionável) sem virar micro-delta? | um parecer por alavanca, antes do desenho |

### 7. A distância para o Fritchii é sobreposição, não trabalho (correção da seção 2, a pedido do usuário)

A pergunta do usuário: "Clang e uns remendos que dão 5 FPS são a desculpa para 20 FPS de diferença?" Não são. Os
números:

| Braço (sacada) | Quadro | E (trás) | Frente | Leitura |
| --- | ---: | ---: | ---: | --- |
| Fritchii v6.2 `ONEF=0`, sem render thread (20/11, print, 32.32) | 24,4 ms (41 FPS) | 23,0 ms | 24,2 ms, "Limited by front" | as duas threads trabalham o quadro inteiro, em paralelo |
| Vibeden Base+`pin`, `99a68c0` (sem stats) | 36,1 ms (28 FPS) | 22,6 ms de trabalho (perfil `095547`) | ~11,9 ms de trabalho (perfil) | trabalho igual ou menor, e o quadro é ~12 ms mais longo |
| Vibeden Base+`pin`, `99a68c0` (stats, `095412`) | 37,5 ms | 29,2 ocupado + 8,2 ocioso | 16,1 ms esperando o E | o E para e a frente para, alternados: 3.213 drenos/s |

- **Remendos por título: ~0.** Medido em 17/11, andando: com os mods Max Resolution e Dynamic FPS carregados, 24,5
  FPS; sem eles, 23,8 (`084913` contra `083651`, `logs/INDEX.md`).
- **Compilador: alguns ms no máximo.** Ele encurta trabalho, e o nosso trabalho já é igual ou menor que o do Fritchii
  sem render thread.
- **O resto, ~10–12 ms/quadro, é serialização.** O E do Fritchii trabalha 23,0 ms num quadro de 24,4 ms, e a frente
  dele nunca para. O nosso trabalha ~22,6 ms num quadro de ~36 ms. Entre um e outro, a frente drena o E ~120 vezes por
  quadro e os dois esperam um pelo outro. O Fritchii responde o acquire sem drenar: liberação na fila, `gequal` com
  guarda, igual opcional, válvula de poll (`findings.md`; ConversaDefinitiva, Bloco 2). Também pula a espera da lista
  escrita pela GPU (`LIST_WAIT_SKIP`). Aqui o igual é recusado desde o `Lote1-B1`, por exatidão, e o corte de lista
  também drena.
- **De 41 para 55 FPS, o salto é a render thread do Fritchii.** Aqui ela custa 2 FPS, por causa dos 10,75 ms de
  imposto da divisão (seção 3). Esse é o C.

**Consequência para o plano:** B não espera o Passo 0. É a escolha de "exato e lento" que o `AGENTS.md` 4.1 manda
trocar por "relaxado sob política": resposta do acquire sem dreno, com modo `verify` contando respostas erradas e o
exato selecionável. A trava de boot do `Lote1-B1` vira o caso a resolver no desenho, não o motivo para recusar o igual.
O compilador continua como aposta barata em paralelo, não como explicação.

**Graus:** Fritchii por print do usuário com as estatísticas dele; nosso trabalho por perfil de CPU (instrumentos
diferentes, uma medida de cada). Se uma medida das duas com o mesmo instrumento mostrar o E do Fritchii bem mais leve
que o nosso, a leitura "sobreposição, não trabalho" cai e C sobe para primeiro.

### 8. O que as capturas do Concurrency Visualizer mostram, lidas pixel a pixel (corrige a ordem da seção 7)

As seções 1–7 foram escritas sem abrir os prints do `CvTrace`; esta seção corrige isso.

**Método.** Em cada print, li o estado de cada thread pixel a pixel: verde é execução, vermelho é sincronização, roxo
é E/S. A escala é de 7,15 px por ms, cerca de 0,14 ms por pixel. Depois alinhei as threads de prints que mostram a
mesma janela.

- **Janela A, 3.522–3.627 ms:** prints de F, VulkanWorker, FenceManager, E e R.
- **Janela B, 3.416–3.522 ms:** prints de E, R e apresentação.

Contexto da captura: Combo, `99a68c0`, profiler ligado, quadro de ~45 ms.

**1. Uma vez por quadro, tudo para junto, e só a GPU do host trabalha.** Janela A, tempos em ms:

| Parada | F | FenceManager | E | R | VulkanWorker | Núcleo do jogo |
| --- | --- | --- | --- | --- | --- | --- |
| 3.524–3.531 | E/S 6,7 | E/S 8,0 | parado 6,7 | parado 7,7 | sem trabalho 8,1 | `30468` parado 10,6 |
| 3.569–3.579 | E/S 9,2 (`WaitSubmittedListCopyTick`) | E/S 10,3 | parado 9,4 | parado 9,5 | sem trabalho 10,3 | `25712` parado 11,5 |
| 3.619–3.626 | E/S 7,0 | E/S 7,8 | parado 7,0 | parado 7,3 | sem trabalho 7,8 | `30468` parado 8,0 |

- **Período:** 45–50 ms, ou seja, uma parada por quadro.
- **Quem está esperando o quê:** F e o FenceManager esperam fences da GPU. O VulkanWorker não tem o que enviar. E e R
  ficaram sem trabalho: F drenou o E e segura o mutex do cache durante a espera. Os núcleos do jogo também param no
  mutex: a pilha de `31072` mostra o desbloqueio por `HandleRasterizerDownload → OnCPURead → GetFlushArea`.
- **Janela B:** as apresentações (PresentWorker acordado pelo VulkanWorker) caem em ~3.443 e ~3.487. Isso é 1–3 ms
  depois das paradas do FenceManager, que vão de 3.433 a 3.439 e de 3.478 a 3.486.
- **Na captura inteira (10,56 s):** F passa 13,7% do tempo em E/S e o FenceManager, 30,8%.

**2. Nenhuma thread está saturada.** Na captura inteira:

| Thread | Execução |
| --- | ---: |
| E | 70,7%, contando a espera ativa |
| R | 53% |
| F | 52% |
| VulkanWorker | 35% |

Preempção é 0%. O limite é uma cadeia de dependências, não uma thread.

**Leitura: CPU e GPU andam em série, uma vez por quadro.**

1. A CPU monta o quadro até precisar de uma command list escrita pela GPU.
2. Aí ela espera a GPU executar tudo o que está na fila antes da cópia da lista.
3. Só então segue até o present.

Enquanto a CPU trabalha, a GPU fica ociosa (Nsight, 20/11: motor 3D ativo 32,7% do tempo). Enquanto a GPU trabalha,
a CPU inteira para.

- **Por que o Combo sofre mais:** com R, a cópia é enviada mais tarde, e a parada aumenta (5–10 ms aqui). Na Base,
  as stats dão 2,7–2,9 ms/quadro para o caminho inteiro das listas. A Base não tem `CvTrace`, então o tamanho real lá
  está aberto.
- **Os drenos de acquire** existem, mas aparecem como hachurado abaixo de 0,14 ms. F fica 34% do tempo em
  sincronização, e isso continua sendo alavanca. Só que **a parada visível é a ida e volta à GPU**.
- **O que a referência faz** (`performance-roadmap.md`, leitura do Lichii; `findings.md`, recomps):
  - **Lichii:** copia a lista no produtor e **suspende só o canal**. O corte espera só o compute e a cópia, e o
    `Nx2ListIndirect` deixa a trás despachar indireto, sem a CPU ler a lista.
  - **Recomps do Switch 2:** deixam o draw indireto na GPU, sem leitura de volta.

**Ordem corrigida:**

1. **Primeiro, tirar a lista escrita pela GPU do caminho crítico do quadro.**
   - **Curto prazo:** enviar a cópia do produtor na hora e não segurar o mutex do cache nem o E drenado enquanto
     espera a GPU.
   - **Estrutural:** executar a lista na GPU (indireto), sem ler de volta na CPU.
   - **Medida, sem código:** um `CvTrace` da Base na mesma cena, para saber o tamanho dessa parada no braço
     principal.
2. **Drenos de acquire**, o item B da seção 7.
3. **E fino**, o item C.

**Limites.** Uma captura só, do Combo, com profiler. Num quadro de 38,5 ms sem profiler, a parada deve encolher.
Mesmo eliminada, ela sozinha vale ~5–10 ms no Combo, não os 20 FPS inteiros. O resto é o trabalho do E nos outros
~30 ms do quadro.

### 9. O gargalo, pelas pilhas: a frente espera a GPU do host, em série, várias vezes por quadro

**Fonte.** Os dois CSVs do `CvTrace` exportados pelo usuário para a janela A (3.522–3.627 ms, 105,5 ms, cerca de 2,3
quadros do Combo com profiler): `anexo-cvtrace-sincronizacao-janela-3522-3627.csv`, a árvore de pilhas de todo o
tempo bloqueado, e `anexo-cvtrace-resumo-threads-janela-3522-3627.csv`. O resumo bate com a leitura pixel a pixel da
seção 8. Exemplo, F: 48,5 ms em execução, 30,6 ms em sincronização e 26,5 ms em E/S, contra 47, 30 e 29 ms na
leitura por pixel.

**F (frente) bloqueada 57,1 ms de 105,5 (54%):**

| Onde F para (pilha) | Tempo | Vezes | Espera por |
| --- | ---: | ---: | --- |
| `ProcessGpuWrittenEntry → … → WaitSubmittedListCopyTick → MasterSemaphore::Wait` (E/S) | 26,5 ms | ~3 | **GPU do host** |
| `ProcessSemaphoreTriggerMethod → ForceFencesForAcquire → ReleaseFences(true)` | 11,0 ms | 10 | **GPU do host**: o código diz que espera "a GPU do host terminar tudo o que recebeu" (`puller.cpp:256-257`) |
| `ProcessSemaphoreTriggerMethod → Drain` e `CanResumeNativeAcquire → Drain` | 16,6 ms | 54 | E (drenos de acquire) |
| `WaitListCutSlow` | 2,8 ms | 8 | E (corte de lista) |

**As outras threads:**
- **E** fica bloqueado 41,7 ms. Destes, 38,7 ms são o laço sem trabalho, esperando F publicar, e só 3,0 ms são
  esperas dentro do próprio trabalho.
- **R** espera o E (58 ms). O **VulkanWorker** fica sem trabalho (72 ms).
- **Núcleos do jogo:** quase todo o bloqueio é `PhysicalCore::Idle` (180 ms somados entre os núcleos). O jogo tem
  folga de CPU e não é o limite.

**Leitura.** O quadro é ditado pela frente. A frente passa ~35% do tempo esperando **a GPU do host terminar**, por dois
caminhos, e ~18% esperando o E. O E e o R passam fome atrás dela.

- **A espera forçada no acquire** é feita por efeito colateral. O comentário em `puller.cpp:579-581` diz: "a liberação
  que satisfaz um acquire nativo não atendido vem de command lists de outro canal ou da CPU do jogo, não da GPU
  terminando". A espera existe para entregar o que o fence manager segura, que o jogo pode ler.
- **O padrão `quiet` só pula a espera quando o fence manager não tem nada pendente**, e num quadro cheio quase sempre
  tem.

Na captura, isso dá ~16 ms/quadro de frente parada esperando a GPU, mais ~8 ms esperando o E. Enquanto isso, a GPU tem
folga (Nsight, 20/11: motor 3D ativo 32,7%).

**Testes, sem código, no `99a68c0` (Base+`pin`, sem stats, sacada e andando):**
1. **`native_acquire_fences=idle` contra o padrão.** A política já existe: libera só o que a GPU terminou e move a
   espera forçada para o turno ocioso. Mede o tamanho do primeiro caminho. O risco é imagem, pelo dado que o jogo lê
   (V1.5): conferir a imagem.
2. **`gpu_written_lists=off`, só como teto**, porque a imagem perde a folhagem. Mede o tamanho do segundo caminho.
3. **Um `CvTrace` da Base**, a mesma janela de exportação (resumo por thread e sincronização), para os mesmos números
   no braço principal.

**Ordem que sai disto** (substitui a da seção 8):
1. **Tirar a GPU do host do caminho da frente.**
   - **Acquire:** não forçar a fila inteira da GPU por um acquire cuja liberação não vem dela. Entregar só os fences
     que o jogo vai ler, ou só o que já terminou.
   - **Lista escrita pela GPU:** enviar a cópia logo após o produtor, suspender só o canal e, como forma final,
     despachar na GPU sem ler de volta (`Nx2ListIndirect` no Lichii; recomps).
2. **Drenos de acquire para o E.**
3. **E fino.**

**Graus.** Uma captura, Combo, com profiler e janela de 2,3 quadros. As pilhas e o comentário do código foram
verificados (`puller.cpp:256-257`, `:579-596`). O tamanho na Base é hipótese até os testes 1–3.

### 10. Medida precisa: 37 quadros do `kernel.merge.etl` (Combo sem stats, 2026-11-22 12:37)

> **Correção na seção 12:** os ms de "espera pela GPU" desta seção estão superestimados. Parte deles era espera de dreno vencendo por tempo.

**Fonte e método.** A captura `vibeden_2026-11-22_123722` do Concurrency Visualizer (1,67 s, processo 31808) não foi
arquivada no repositório: o zip tem 13,8 MB e está com o usuário. Li os eventos do kernel direto do binário:

| Evento | Quantidade |
| --- | ---: |
| Trocas de contexto (`CSwitch`) | 223 mil |
| "Quem acordou quem" (`ReadyThread`) | 114 mil |
| Pilhas | 450 mil |
| Amostras de CPU | 14 mil |

O ETL não traz nomes de thread, e não usei PDB. Os papéis saíram de quem acorda quem e do módulo das amostras:

| Thread | Papel | Como foi identificada |
| --- | --- | --- |
| F | frente | acordada pelo E 1.108 vezes |
| E | trás | acorda R e worker |
| R | render thread | acordada pelo E |
| VulkanWorker | envia ao driver | 75% das amostras em `nvoglv64.dll` |
| Present | apresentação | acordada pelo worker 41 vezes, que é o FPS |
| FenceManager | provável | acordada por E, F e interrupção |

Os quadros vão de present a present: 37, média de 44,9 ms com o profiler.

**Esperas por quadro, exatas pelo kernel:**

| Quem espera | Por quem | ms/quadro | Vezes/quadro | Mediana por espera |
| --- | --- | ---: | ---: | ---: |
| F | GPU, via FenceManager (fence forçado no acquire) | 5,41 | 4,6 | 1,03 ms |
| F | GPU, por interrupção (tick da cópia da lista e outras) | 4,15 | 7,3 | 0,12 ms (máx. 9,1) |
| F | E (drenos) | 9,25 | 27,4 | 0,31 ms |
| E | F (fome) | 10,50 | 13,8 | — |
| R | E | 19,0 | 8,1 | — |
| VulkanWorker | R e E | 23,2 | 78 | — |

**Por quadro, as quatro linhas principais.** Mediana, mínimo e máximo, em ms:

| Medida | Mediana | Mín. | Máx. |
| --- | ---: | ---: | ---: |
| Quadro | 43,5 | 38,9 | 70,1 |
| F esperando a GPU | 9,7 | 4,4 | 36,0 |
| F esperando o E | 9,2 | 7,7 | 17,3 |
| E com fome | 10,6 | 6,4 | 36,0 |

**O tempo do quadro acompanha a espera da frente pela GPU.**

| Amostra | Correlação | Inclinação |
| --- | ---: | ---: |
| 37 quadros | 0,87 | 0,92 ms de quadro por ms de espera |
| Sem o quadro de 70 ms | 0,58 | 0,74 |

A espera da F pelo E não varia junto (de 7,7 a 17,3 ms).

**Leitura.** Medido em 37 quadros, a frente para ~10 ms por quadro esperando a GPU do host, em ~12 esperas. Isso
confirma, com a captura inteira, o que as seções 8 e 9 viram em 2,3 quadros. Por quadro, o E fica com fome ~11 ms.

Pela inclinação, tirar essa espera devolveria uns 7–9 ms por quadro no Combo com profiler. Isso é extrapolação: a
menor espera vista foi 4,4 ms.

**Achado novo.** O VulkanWorker roda ~15 ms por quadro, quase tudo dentro do driver (`nvoglv64.dll`), e é serial até
o present. Hoje ele fica ocioso ~29 ms por quadro esperando R e E, então não é o limite. Mas é o próximo piso, uns 65
FPS, depois que a frente parar de esperar a GPU.

**Graus e limites.**
- **Verificado:** as contagens, durações e quem acordou quem.
- **Hipótese:** o papel do FenceManager, deduzido do comportamento.
- **O tempo "rodando" inclui espera ativa (spin):** o E, o R e a F giram antes de dormir.
- **A captura é do Combo com o profiler ligado.** A Base precisa da mesma captura de 2–3 s.
- **Os scripts de leitura** estão na sessão de revisão; viram ferramenta em `tools/` se o planejador pedir.

### 11. Base contra Combo, mesma build, medido pelo kernel: o gargalo muda de lugar

> **Correção na seção 12:** os ms de "espera pela GPU" desta seção estão superestimados. Parte deles era espera de dreno vencendo por tempo.

**Fontes.** Duas capturas do Concurrency Visualizer, lidas como na seção 10. Nenhuma das duas está no repositório:
os zips estão com o usuário.

| Captura | Configuração | Quadros | Quadro com profiler |
| --- | --- | ---: | ---: |
| `123722` | Combo sem stats | 37 | 44,9 ms (38,5 ms sem ele) |
| `125717` | Base, perfil `play` | 39 | 47,7 ms (~36 ms sem ele) |

A build é a mesma: os endereços das amostras coincidem. O profiler grava uma pilha a cada troca de contexto e pesa
mais na Base (+33%) que no Combo (+17%). Por isso, compare a forma, não os ms absolutos.

**Valores por quadro.** Média; entre parênteses, a correlação com o tempo do quadro.

| Medida | Combo | Base |
| --- | ---: | ---: |
| E na CPU, contando espera ativa (~10% das amostras dele) | 31,7 ms (+0,41) | 38,5 ms (+0,59) |
| E com fome, esperando a F | **11,4 ms (+0,87)** | 6,9 ms (+0,10) |
| … durante a qual a F esperava a GPU | **9,4 ms (+0,87)** | 5,5 ms (−0,02) |
| … durante a qual a F rodava | 0,9 ms | 0,7 ms |
| F esperando o E (drenos) | 10,0 ms (+0,37), 27 por quadro | **18,2 ms (+0,94)**, 44 por quadro |
| F esperando a GPU, total | 10,3 ms | 6,2 ms |

**Leitura.**

1. **Combo: o limite é a frente presa na GPU.** O E passa fome 11,4 ms por quadro, e em 9,4 ms disso a frente está
   esperando a GPU. Isso varia junto com o quadro (0,87). Hoje o trabalho do E nele (31,7 ms) é menor que o da Base.
2. **Base: o limite é o trabalho do E.** O quadro acompanha quanto a frente espera o E (0,94). O E fica na CPU ~81%
   do quadro e, desse tempo, ~10% é espera ativa. Os ~5,5 ms por quadro de fome causada pela GPU existem, mas são
   constantes. Por isso não aparecem na correlação, e ainda assim estão no caminho, porque é o E que limita.
3. **Consequência:** tirar a GPU do caminho da frente vale nos dois braços, e no Combo é o que manda.
   - **Combo:** sem os ~9 ms de fome causada pela GPU, o quadro tenderia a ~E + resto: cerca de 34–36 ms com profiler,
     contra 47,7 da Base com profiler. O Combo passaria a ser o braço rápido.
   - **Base:** o ganho é menor, ~5 ms com profiler, e o resto exige cortar ou dividir o trabalho do E.

**O que é a espera da frente pela GPU, nos dois braços:**
- **~4,6–4,9 vezes por quadro:** espera pelo FenceManager. Mediana de 0,94–1,03 ms, total de 4,6–5,4 ms por quadro.
  É o fence forçado do acquire (seção 9, `puller.cpp:256-257`, `:579-596`).
- **3,9–7,3 vezes por quadro:** espera direta por interrupção da GPU, total de 1,6–4,2 ms por quadro. A maior parte
  é a cópia da lista (seções 8 e 9).

**Teste que decide, sem código (corrigido na seção 14).** `native_acquire_fences=idle` contra o padrão `quiet`, no
Combo e na Base, **só como teto de velocidade**. O `idle` já quebrou o brilho do Ocarina em 14/11 (`speed-round.md`
V1.5) e não pode virar padrão. O conserto, se o teto for grande, é entregar o que a espera forçada entrega sem a
frente esperar a GPU inteira.

**Graus.**
- **Verificado:** as contagens e durações do kernel; a mesma build nos dois braços.
- **Hipótese:**
  - os papéis das threads, deduzidos de quem acorda quem e do módulo das amostras;
  - que os laços quentes (40% das amostras do R, 28% das da F, ~10% das do E) sejam espera ativa, porque não há
    símbolos;
  - as projeções de quadro.

### 12. Correção das seções 10 e 11: as esperas da frente classificadas pelo ponto do código, não por quem acordou

**Retirada.** Nas seções 10 e 11 contei como "frente esperando a GPU" toda espera em que a frente foi acordada por
interrupção. Separando pelo ponto do código onde a frente parou (a pilha gravada na troca de contexto), o ponto
dominante, `vibeden.exe+0xbfff0d ← +0xbfe0bb`, é acordado pelo E em 69% (Combo) e 93% (Base) do tempo. As acordadas
"por interrupção" nesse ponto são a espera do dreno vencendo por tempo, não a GPU. O ponto é a espera do dreno, `GpuSplit::WaitForPosition`; o nome foi confirmado na seção 13.

**Números corrigidos, média por quadro (correlação com o quadro):**

| Medida | Combo (`123722`, 37 quadros) | Base (`125717`, 39 quadros) |
| --- | ---: | ---: |
| F esperando GPU ou fence (pontos acordados pelo FenceManager, `+0xbbcab2`, `+0x5a536e`) | **6,7 ms (+0,84)** | **5,1 ms (−0,02)** |
| F esperando o E (pontos de dreno) | 13,1 ms (+0,37) | **19,3 ms (+0,94)** |
| E com fome | 11,4 ms (+0,87) | 6,9 ms (+0,10) |
| … durante a qual a F esperava GPU ou fence | **6,0 ms (+0,84)** | 4,5 ms (0,00) |

**O que continua de pé:**
- No Combo, o quadro acompanha a espera da frente pela GPU (0,84).
- Na Base, o quadro acompanha o trabalho do E (0,94).

**O que encolhe:** o ganho direto de tirar a GPU do caminho da frente passa a ser ~6 ms por quadro no Combo e
~4,5 ms na Base, com profiler. A seção 11 projetava ~9 ms no Combo.

**Pontos de espera da frente ligados ao FenceManager e à GPU** (endereços para nomear com o PDB):

| Ponto (primeiras molduras em `vibeden.exe`) | ms/quadro, Combo | ms/quadro, Base | Quem acorda |
| --- | ---: | ---: | --- |
| `+0xc76cfc ← +0xc74e65 ← +0xc0d707 ← +0xc0ee1b` | 2,8 | 2,2 | FenceManager, 100% |
| `+0xc0037d ← +0xbe4bfa ← +0xbe0588` | 1,2 | 1,1 | FenceManager 59–68%, E 32–38% |
| `+0x5a536e ← +0xc1e2ea ← +0xc1f75d` | 0,9 | 0,4 | interrupção e FenceManager |
| `+0xc707e5 ← +0xb45827` (só na Base) | — | 0,9 | FenceManager |
| `+0x499e73 ← +0xcfc075` | 0,7 | — | FenceManager |
| `+0xbbcab2 ← +0xbbbff3 ← +0xbdde9b` | 0,4 | 0,4 | interrupção (GPU) |

Os nomes destes pontos estão na seção 13.

### 13. Nomes confirmados com o PDB da build `99a68c0626` (`llvm-symbolizer`, rodado pelo usuário)

Os endereços das seções 11 e 12 foram resolvidos com o PDB da mesma build. Isso confirma os papéis e os pontos de
espera que eram hipótese.

**Onde a frente para.** Valores em ms por quadro, com o profiler ligado:

| Ponto | Função (arquivo:linha) | O que é | Combo | Base |
| --- | --- | --- | ---: | ---: |
| `+0xbfff0d ← +0xbfe0bb` | `GpuSplit::WaitForPosition` (`gpu_split.cpp:391`) ← `Drain` (`:345`), chamado por `ProcessSemaphoreTriggerMethod` (`puller.cpp:545`), `CanResumeNativeAcquire` (`:431`) e `ProcessGpuWrittenEntry` (`dma_pusher.cpp:510`) | **dreno**: a frente espera o E por acquire e por lista escrita pela GPU | 9,5 | 14,8 |
| `+0xc76cfc ← +0xc74e65 ← +0xc0d707 ← +0xc0ee1b` | fence manager ← `RasterizerVulkan::ReleaseFences` (`vk_rasterizer.cpp:3881`, `WaitPendingFences(force)`) ← `ForceFencesForAcquire` (`puller.cpp:277`) ← `ProcessSemaphoreTriggerMethod` (`:592`) | **fence forçado no acquire**: a frente espera a thread de fences, que espera a GPU | 2,8 | 2,2 |
| `+0xc0037d ← +0xbe4bfa` | `GpuSplit::WaitListCutSlow` (`gpu_split.cpp:422`) ← `DmaPusher::Step` (`:198`) | corte de lista, esperando o E | 1,2 | 1,1 |
| `+0x5a536e ← +0xc1e2ea ← +0xc1f75d` | `condition_variable_any::notify_all` ← `Scheduler::DispatchWork` (`vk_scheduler.cpp:155`) ← `SubmitExecution` (`:558`) | a frente envia trabalho e espera o mutex da fila do worker | 0,9 | 0,4 |
| `+0xc707e5 ← +0xb45827` | `RasterizerVulkan::OnCachedWrites` (`vk_rasterizer.cpp:3678`, `buffer_cache.mutex`) ← `GPU::Impl::InvalidateGPUCache` (`gpu.cpp:264`) | a frente espera o mutex do cache, segurado pela thread de fences | — | 0,9 |
| `+0xbbcab2 ← +0xbbbff3` | `KeplerCompute::FrontRunMacro` (`kepler_compute.cpp:651`) ← `FrontCallMultiMethod` | macro de compute rodando na frente | 0,4 | 0,4 |

**Espera ativa confirmada** (parcela das amostras de CPU de cada thread):

| Thread | Onde gira | Parcela |
| --- | --- | ---: |
| F | `WaitForPosition` (`gpu_split.cpp:391`) | 27–29% |
| R | `Channel<64>::Loop` (`render_thread.h:548`) | 40% |
| E | `BackLoopImpl` (`gpu_split.cpp:645`, `:688`) | 10–12% |
| E, só no Combo | `Channel<64>::Park` (`render_thread.h:511`) | mais 6,8% |

Parte do "E na CPU" da seção 11 é, portanto, espera. Exemplo de trabalho real nas amostras do E:
`Maxwell3D::ProcessDirtyRegisters` com 2,1–2,4%.

**O que muda na leitura:**
- **O maior ponto de espera da frente pela GPU, nos dois braços, é o fence forçado do acquire** (2,2–2,8 ms por
  quadro), não a cópia da lista. A espera de 9,26 ms em `WaitSubmittedListCopyTick`, vista na captura das 11:00, não
  aparece entre os pontos principais destas duas capturas de 2 s.
- **Somam-se a isso dois pontos de disputa de mutex** com a thread de fences e com o worker (0,4–0,9 ms cada).
- **O dreno por acquire e por lista** (9,5 ms no Combo, 14,8 na Base) é espera pelo E. Na Base é o sintoma de o E
  ser o limite.

**Ainda em aberto:** por que `WaitListCutSlow` é acordado pela thread de fences em 59–68% das vezes. E
`+0x499e73 ← +0xcfc075` (`DeduplicatePendingImageDownloads`, 0,7 ms no Combo) ainda não tem papel claro.

### 14. Teste do fence forçado: especificação para o Windows

**O que mede.** Quanto a espera forçada do acquire custa hoje, em ms por quadro. É a maior espera da frente pela GPU
nas capturas: 2,2–2,8 ms/quadro com profiler (seção 13). Lembrete: o `idle` quebra o brilho do Ocarina
(`speed-round.md` V1.5). O jogo lê sem sincronizar um buffer escrito pela GPU (hipótese: a exposição), e é a espera
forçada que entrega esse buffer a tempo, junto com 0,4–20,9 MB/s de downloads e os lotes de queries. Por isso a
imagem do braço `idle` não decide nada; só o tempo de quadro.

**Build e cena.** `99a68c0626`, já compilado, sem recompilar. Ocarina na sacada, mesmo save, Link parado, mesma
câmera. Configuração de sempre: 1×, SMAA, ScaleForce, Bc3, `vram_usage_mode=Aggressive`. Perfil `custom`, sem
`EDEN_BACK_THREAD_STATS`.

**Braços** (perfil `custom`, campo de variáveis):

| Braço | Variáveis |
| --- | --- |
| B0, Base | `EDEN_POLICY=gpu_thread_placement=pin,uniform_stream_reuse=keep` |
| B1, Base sem a espera | `EDEN_POLICY=gpu_thread_placement=pin,uniform_stream_reuse=keep,native_acquire_fences=idle` |
| C0, Combo | `EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,uniform_stream_reuse=keep` |
| C1, Combo sem a espera | `EDEN_POLICY=gpu_thread_placement=pin,render_thread=on,macro_query_reads=stale,uniform_stream_reuse=keep,native_acquire_fences=idle` |

**B0 e C0 já existem e não se repetem.** São os prints de hoje, da mesma build, sem stats:
`anexo-oot-pin-keep-semstats-28fps.jpg` (36,1 ms) e `anexo-oot-combo-keep-semstats-26fps.jpg` (26 FPS). As 7
partidas de hoje rodaram com `native_acquire_fences=quiet` (origem: padrão, conferido nos `.info`); nenhuma usou
`idle`. **Partidas novas: só B1 e C1, uma de cada.**

A comparação com os prints da manhã é triagem. Só se a diferença cair entre 1,5 e 3 ms/quadro é que se pede o par no
mesmo horário.

**Em cada partida:** carregar o save e esperar o overlay sair de "settling", 60 s depois do carregamento. Tirar um
print do overlay (Frametime avg, FPS, 1% low, >40 ms/min) e guardar o log com o `.info`. Conferir no log a linha
`[Policy] effective` com `native_acquire_fences=idle (origin: EDEN_POLICY)` nos braços B1 e C1. No B1 e no C1, anotar
se o brilho pisca: é esperado, só confirma que a espera foi tirada.

**Opcional, só se o teto der grande: uma partida de B1 e uma de C1 com `EDEN_BACK_THREAD_STATS=1` somado às variáveis.** As linhas
`Acquire fence waits (D5)` e `Split drains by caller` mostram quantas esperas forçadas houve e o que entregaram.

**Regra de decisão.** Compara-se B1 com B0 e C1 com C0.

| Diferença | Decisão |
| --- | --- |
| < ~1,5 ms/quadro nos dois braços | O fence forçado sai da lista. Próximo alvo na Base: o trabalho do E. |
| ≥ ~3 ms/quadro no Combo ou na Base | Abre desenho: entregar à memória do jogo os downloads e queries que a espera forçada entrega, antes de o jogo ler, sem a frente esperar a fila inteira da GPU. O `idle` continua só como teto. |
| Entre um e outro | Repetir os pares, para separar efeito de ruído. |

### 15. Resultado do teste 14: a espera forçada do acquire custa 3,5 ms/quadro na Base e ~5 ms no Combo

**Fonte.** Prints do overlay sem stats, mesma build `99a68c0626` e mesma cena. Uma partida por braço. B0 e C0 são da
manhã; B1 e C1, da tarde. Os arquivos estão na pasta da rodada:
`anexo-oot-pin-keep-idle-semstats-31fps.webp`, `anexo-oot-combo-keep-idle-semstats-29fps-a.webp` e `-b.webp`.

| Braço | Quadro médio | FPS | `1% low` | >40 ms/min | Janela do overlay |
| --- | ---: | ---: | ---: | ---: | --- |
| B0, Base (`pin`, `keep`) | 36,1 ms | 28 | 24,2 | 14,8 | settling, 32 s |
| **B1, Base + `idle`** | **32,6 ms** | **31** | **25,1** | **4,4** | settling, 27 s |
| C0, Combo (`pin`, `render_thread`, `stale`, `keep`) | 39,6 ms | 26 | 21,5 | 350,9 | settling, 38 s |
| **C1, Combo + `idle`** (duas leituras) | **34,1–34,7 ms** | **29** | 21,8–23,9 | 19–54 | settled, metades diferem 1,2% e 2,9% |

**Diferenças:**
- **Base:** −3,5 ms/quadro, −9,7%.
- **Combo:** −4,9 a −5,5 ms/quadro, −13 a −14%, com as quedas acima de 40 ms indo de 351 para 19–54 por minuto.

As duas passam do limiar de 3 ms com folga, maior que o ruído de uma partida (~0,5 ms). Pela regra da seção 14,
**abre-se o desenho.**

**Imagem.** O brilho lavado aparece no B1 e na segunda leitura do C1: os prints estão mais claros e enevoados que os
de B0 e C0. É o defeito conhecido do V1.5. **O `idle` continua sem poder ser padrão.** Com imagem certa, B1 cumpriria
a meta do `AGENTS.md` na sacada parada: média ≥30 FPS, `1% low` ≥25 e quedas perto de zero.

**Retirada.** "Sem a espera pela GPU, o Combo passaria a ser o braço rápido" (seção 11). Com `idle`, o Combo ficou em
34,1–34,7 ms contra 32,6 ms da Base: continua 1,5–2 ms atrás.

**O desenho a abrir (classe contrato; ordem do planejador, revisão do revisor).**

- **Problema.** No acquire não atendido, `ForceFencesForAcquire` (`puller.cpp:277`) → `ReleaseFences(true)` →
  `WaitPendingFences(force)` faz a frente esperar **todos** os fences pendentes. Isso é a fila inteira da GPU. A
  espera existe para entregar à memória do jogo os downloads de buffer (0,4–20,9 MB/s) e os lotes de queries que os
  fences carregam: o jogo lê um desses buffers sem sincronizar (V1.5).
- **Pergunta 1:** o que exatamente o jogo precisa ver antes de seguir? Só os fences que carregam entrega, ou todos?
- **Pergunta 2:** dá para a entrega chegar cedo, sem a frente esperar? Duas formas possíveis:
  - **Cedo na GPU:** enviar a cópia de download logo depois do trabalho que escreve o buffer, para a GPU terminá-la
    antes de a frente chegar ao acquire.
  - **Cedo na memória do jogo:** a thread de fences entrega assim que a GPU sinaliza, sem depender de quem consulta.
- **O que derruba o desenho:** o brilho variar com ele ligado, ou o ganho medido ficar abaixo de 3 ms/quadro, que é o
  teto que o `idle` deu.

## Abertura a 48–60 FPS — primeira captura na Base

O jogador observa a oscilação desde antes dos blocos recentes. Em `382d5611a8`, a Frente já drenava a Engine ao ler listas escritas pela GPU, e o snapshot podia chamar `DownloadMemory` e `Finish`. A mudança `a9bcbbd4` introduziu a espera pela cópia do produtor. Um segundo candidato é o acquire de semáforo. As medidas de ambos na sacada servem para escolher as pilhas a procurar. Falta medir o custo de cada um na abertura.

1. **Windows, build Release atual com símbolos correspondentes.** Reutilizar a Base + pin + keep já medida, R desligada, limite e VSync habituais, sem stats extras. Registrar SHA, políticas efetivas e modo de apresentação. Rodar a abertura sem pular. Na primeira passagem guardar o CSV de frametimes e anotar o marco visual da queda e o tempo desde o primeiro plano da abertura. Fechar o jogo normalmente para gravar o CSV.
2. **Segunda passagem, mesma Base e cache preservado.** Iniciar o Concurrency Visualizer antes do marco, idealmente com 5 s de antecedência, e continuar pelo menos 5 s após a recuperação. Se a queda for logo no início, começar a coleta antes da abertura. Guardar a sessão bruta, os símbolos da build, log, arquivo .info e CSV dessa execução. Anotar um marco comum com horário nas duas linhas do tempo. Para atribuir um quadro individual, alinhar por eventos de apresentação com o mesmo relógio ou marcador identificável nas duas fontes. Se houver apenas um marco visual, limitar a conclusão ao trecho. O comando do roteiro Windows `vibeden.ps1 logs -Pack` reúne logs e CSV das sessões salvas. Guardar a sessão do Visualizador separadamente. [Roteiro Windows](tools/windows/README.md)
3. **Revisor, trabalhar nos dados da mesma execução.** Selecionar a primeira sequência de presents com intervalos próximos de 20–21 ms e um trecho vizinho a aproximadamente 16,7 ms. Se houver apenas um quadro longo seguido de quadros regulares, examinar esse quadro. Comparar quem produziu o último trabalho antes de cada present, a pilha da espera e a pilha de desbloqueio. Anotar se a captura reproduziu a queda da primeira passagem. Se a espera aparecer só com o profiler, repetir uma passagem sem ele antes de atribuir causa.
4. **Decisão para o próximo delta.** Se F atrasar o envio em `ProcessGpuWrittenEntry`, ligar faixa da entrada e tick à cópia. Se F estiver em `CanResumeNativeAcquire`, identificar o canal, endereço, condição e produtor que satisfaz o acquire, incluindo se E tinha trabalho executável durante a pausa. Se F e E entregarem a tempo, seguir o submit até GPU, present e pacing. Se a primeira passagem isoladamente cair no mesmo corte, procurar criação de pipeline ou upload e repetir com o cache aquecido. Entrega do revisor: uma linha temporal lenta e uma regular, cada qual com intervalo, thread, pilha e evento que liberou o avanço. Implementar somente quando essa diferença apontar um mecanismo testável.
