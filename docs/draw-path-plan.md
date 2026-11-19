# Caminho do draw: plano

Plano do trabalho grande de desempenho na thread de trás: o draw guardado, as escritas de registrador em bloco e os
custos fixos por draw. A ordem entre este e os outros itens está em `plan.md`; a medida que o motiva, em
`speed-round.md` V10.1 a V10.6. Estado: **rascunho para o usuário e para o revisor**; nada daqui foi ao codador além
da medida (DP0). Revisão arquitetural de 2026-11-14: separação de responsabilidades, Regra da Dependência e camadas
concêntricas (3.1 a 3.3). São requisitos propostos para o desenho fechado; não há ganho nem integração demonstrados.
As versões anteriores das seções 2 a 7, 9 e 10, e as seções 11 (E2a, desenho) e 12 (DT), estão em `history/draw-path-plan-record.md`.

| Item | O quê | Estado | Onde |
| --- | --- | --- | --- |
| DP0 | medida: contadores do caminho do draw e simulação das formas de guardar | `encerrado`: rodada e recorte por tabela lidos (7.3) | 7.3 |
| DP1 | geração por slot nos caches (view, imagem, sampler, buffer) | `em desenho` | 4.2, 7 |
| DP2 | draw guardado, seção de texturas | `em desenho`, adiado: o recorte por tabela só passa o portão no Ocarina (7.3) | 4, 7.3 |
| DP3 | draw guardado, seções de storage e de buffers | `em desenho`; espera DP2 no Windows | 4.4, 7 |
| DP4 | uniformes: cópia de bytes iguais pulada; tradução do endereço | `aberto`; espera DP0 | 6, 7 |
| DP5 | escritas de macro em bloco | `em desenho` (pré-desenho em `ocarina-walk-design.md` 5); espera DP0 | 5, 7 |
| DP6 | custos fixos por draw (filtro do `FlushCaching`, chave do pipeline, LRU) | `aberto`; espera DP0 | 6, 7 |
| E2a | escritas do jogo: a resposta "segurada" sem a trava dos caches | medido no FE (15): ~10% sem estatísticas; padrão `mirror` no `dev` (`35d99b41`); diff `aprovado`; A/B devido | 11, 15, 28 |
| DT | arrays de tabela de textura em descriptor set próprio, guardado por array | `parado` (rascunho no registro, 12) | registro 12 |
| GW | medida: esperas de GPU fora da trás por origem | `encerrado`: são fences da frente (15) | 13, 15 |
| MD | leituras de memória de macro sem o dreno (desenho próprio) | padrão `snapshot` no `dev`; medido (19): 93% sem dreno, ~1 FPS no Ocarina, FE 25 → 28 junto com `mirror`; resíduos como deixa MD-D2; promoção usa `drain` | 14, 14.4, 29.5 |
| ED | declaração do que cada entrada do anel escreve, como tabela única para MD, UM e barreiras | `aberto`; primeira versão: a tabela do relato de MD-0 (registro, 14.2) e as classes de 14 | 3.4 |
| FA | arena por quadro para os temporários por draw da trás | `aberto`; localizada, depois dos protótipos | 3.4 |
| CL1 | cortes locais 1 (`draw_shortcuts`) | medido (19): 0 diferenças; o preparo do draw é caminho crítico (21), ganho em quadro a medir no A/B | registro 18.2, 18.4; 19, 21 |
| GC | leitura de relógio do jogo sem as barreiras (`guest_counter_read`) e contadores dos callbacks por núcleo | medido (21): o núcleo 0 gira em espera, 8 milhões de leituras/s; A/B de `plain` contra `fenced` devido | 19.1, 21 |
| ID | invalidação que não muda nada sem as duas travas (`quiet_invalidations`) | medido (22): 0 divergências; trás −2,7 ms por quadro entre builds; A/B no mesmo build devido | 20.1, 20.4, 22 |
| PD | o draw em paralelo: lados de textura e de buffer, estado como dado, pacote de draw | PD-1a: `split` padrão (25.1); PD-1b: `parallel` opcional (26.2); PD-2 E1–E3 `aprovado`; E4 `aprovado` (B8 fechado, 29.21); **E4e (`handle_tables`) `bloqueado` (PD2-E4e-B1, 31.2); E5 (contagem, clear, relatório, reset e draw sob folga de amostras) `aprovado` (B1 32.5; B3/B4' 32.9; Windows pendente)** | 24, 29, 31, 32 |
| C-3 | acquire respondido sem dreno (`acquire_answer`) e políticas `front_publish` / `quiet` | `verify` 0/0/0/0 e `noted` −3,1 ms em `71204fc` (30.7); `back-idle` −4,8 ms; `quiet` −2,0 ms; previsão de QMD na frente `retirado` (0–3/s); padrões virados no `dev`; `noted` `bloqueado` por C3-B3 (30.8); `back-idle` e `quiet` aprovados para `dev` | 27.1, 30–30.7 |
| CLH | conserto do `command-list-harness` no `dev` | `aprovado` no lote mecânico; harness restabelecido (30.8) | 33 |
| AFF/JCLK | afinidade de threads da GPU (`gpu_thread_placement`) e `CNTPCT` inline no Dynarmic | AFF e JCLK `aprovado` (34.5), ambos opt-in; validação Windows e A/B pendentes | 34 |
| RF | leitura do jogo em página de cache sem o caminho lento | `encerrado`: desligar `use_reactive_flushing` piora e quebra a imagem; as leituras são laço de espera | 20.2, 21 |
| RR1 | escritas de registrador 1 (`ring_shortcuts`) | medido (25): 0 divergências e nenhum ganho em quadro; fica como economia de travas | 23, registro 23.1, 25 |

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

## 13. Esperas de GPU por origem (GW)

Medida só de estatística, `entregue`: a linha `GPU waits off the back thread by origin` (nível completo, grupo `held`,
depois de `Back thread waits`) separa as esperas de `Wait(tick)` fora da trás por origem (fence, apresentação, runtime
do cache de buffers, outras) e as threads do jogo em `WaitForSyncOperation` por núcleo. A especificação e o relato do
codador estão no registro, rótulos 13 e 13.1; a leitura dos perfis sem estatísticas, no rótulo 7.4.

## 29. PD-2 pela fronteira do Fritchii v6: uma thread de render alimentada por draw (planejador, 2026-11-18; desenho por etapas; classe contrato)

**Evidência.** Mesma máquina, sacada: Fritchii `v6.0` 50 FPS com três threads de GPU sobrepostas (frente 18,8 ms, trás
19,3, render 19,3 por quadro); nós 22 a 24 com duas que se revezam (`performance-roadmap.md` 1). Levantamento por
subagente no `xFritchx` `fritchii-v6` (`c36d853`), lido e não rodado; relato em `.git/fritchii-v6-survey.md`, não
versionado. As estimativas de ganho abaixo saem do perfil do v5.8.4 (26.3) e são **hipótese**.

**O que o v6 fez (`one_follower.*`, `vk_one_follower_draw.*`, `vk_mem_stage.*`).** Um estágio novo, `GPURender`, entre a
trás e o worker do Vulkan (que não mudou). **Um pacote por draw** num anel de um produtor e um consumidor; **a trás
corre à frente sem junta por draw**. A trás fica com `FlushCaching`, a busca do pipeline, o lado dos buffers (binds,
uploads e cópias gravados **por valor** num segundo anel) e as palavras de handle de textura. A de render roda o lado
das texturas, o `Configure` (descritores), alvos de render, estado dinâmico, queries e todo `scheduler.Record`, sobre
uma cópia própria dos registradores, conferida contra a engine real. Quando a trás precisa de algo que é da de
render (leitura de volta, invalidação de textura, fence), ela "empresta": estaciona, a de render alcança e roda o
código da trás. Geral, sem teste de título. **Por que PD-1b deu ~1 ms (26.2):** juntava a cada draw.

**Etapas, cada uma desligável e com portão.**

| Etapa | O que entra | Portão |
| --- | --- | --- |
| E1 | lado dos buffers **por valor**, ainda na mesma thread: os `scheduler.Record` do `vk_buffer_cache.cpp` viram comandos num pacote, reproduzidos em ordem logo depois | neutro: imagem igual e quadro dentro de ±1 ms; conferência do pacote contra o caminho direto |
| E2 | a thread de render, com **todo** draw emprestado | mede o preço do salto; nenhum ganho esperado |
| E3 | cópia de registradores da de render, deltas por pacote, conferências que têm de dar 0 | 0 diferenças nos quatro jogos |
| E4 | draws indexados e de arrays deixam de ser emprestados; a trás corre à frente | ganho: 8 a 11 ms da trás (hipótese); se < 3 ms, parar e ler os contadores de empréstimo |
| E5 | clear, query, fence, `wait_for_idle` e dispatch como operações postadas | 2 a 5 ms (hipótese) |

**Contratos.** Produtor único do scheduler (a de render, a partir de E2); dono dos caches: buffers na trás, texturas,
pipelines e queries na de render; W1 por gerenciador, com as invalidações de textura emprestadas até existir carimbo
de página; vida dos buffers presa ao tick do pacote que os usou, não só aos 8 quadros; a frente continua sem
consultar cache. `draw_sides=split` (24.3) já separa os dois lados e é a base; `parallel` (26) sai quando E4 entrar.

**Não se porta:** o remendo "sombras em degraus" (código do jogo, por título). **À parte, exatos e pequenos, depois de
E1:** download da corrida inteira escrita pela GPU numa leitura do jogo (`EXP112`), leitura do relógio sem sair do
código compilado, leituras de volta em fila própria, build por perfil no MSVC.

### 30.6 A trás publica as palavras de semáforo que suas liberações escrevem (planejador, 2026-11-19; três commits `acquire answer from the words the back published`..`puller: acquire_answer answers from the words the back published`; padrão `drain`; revisão devida; só testes dirigidos)

- **Por que:** medido no Zelda (log `205341`, `62ffef9a`): acquires custam 441 ms/s de espera da frente, e os
  acquires prontos depois do dreno foram liberados por QMD 280/s, QMD add 635/s, report 3D 119/s, sem origem 412/s;
  **puller 0/s**. O `noted` de 30 só anotava o puller: respondia 0/s neste jogo.
- **Regra (`engines/acquire_answer.h`, `PublishedWords`, `Decide`):** a trás publica, numa tabela de escritor único
  com atômicos, o valor e a posição de cada palavra de semáforo que uma liberação sua escreve (payload do cache de
  queries: puller, report 3D, QMD release, DMA; e o QMD add), pela chave do endereço de dispositivo escrito. A
  frente responde o acquire GEQUAL por esse valor publicado, sem ler memória do jogo, e faz a próxima lista esperar
  a posição publicada. Liberação anotada na fila continua decidindo antes.
- **Não segue o `FrontQmdView` do xLichx:** o nosso escalonador lê o descritor quando o QMD roda (o SDK o corrige
  enquanto espera); prever na frente pediria ler descritores adiantados. **Não respondido:** QMD ainda na fila,
  contado em "no queued release while compute was queued".
- **Deixa declarada:** a tabela não vê escrita da CPU do jogo nem escritores que não publicam; palavra que só
  avança. `verify` conta `wrong` e `decreased` e loga as primeiras.
- **"Sem origem" da estatística:** tabela de 1.024 células por endereço virtual, só dos produtores que anotam; cai
  ali o report sem liberação, alias da página, colisão e a CPU do jogo (hipótese: a maior parte).
- **Rodou:** `[acquire-answer]` 15 casos (`-O1`, TSan), caso do back-stats, 47 mutantes mortos, msvc-check 0
  achados. **Não rodou:** ganchos do `query_cache.h` e laço da trás sem harness; baterias; build real; jogo.

### 30.7 Rodada das políticas em `71204fc` e virada de padrões no `dev` (planejador, 2026-11-19; `logs/2026-11-19-politicas-71204fc/`)

Cinco partidas no mesmo build (`71204fc`, Zelda na sacada, `EDEN_BACK_THREAD_STATS=1`, `Aggressive`, `Bc3`, `gpu_accuracy=Low`, `render_thread=off`; medido por `perf_report.py`):

- **Base (`223703`, 78..98 s, sd 1,4%):** 19,30 FPS, **51,8 / 51,5 / 59,0 ms**, 2.816 draws/q, frente 26,8 ms/q (3.300 drenos/s), trás 14,54 µs/draw, cauda 787/min >50 ms, `1% low` 6,6 FPS.
- **`acquire_answer=verify` (`224021`, conferência, não mede velocidade):** **0 erros na sessão inteira** (`late=0`, `unlanded=0`, `wrong=0`, `decreased=0`); ~875/s respondidos por publicação (`QMD` 469/s + `QMD add` 406/s; `3D report` 0/s).
- **`acquire_answer=noted` (`224356`, 76..96 s, sd 0,7%):** 20,52 FPS, **48,7 / 48,5 / 54,0 ms (−3,1 ms / −6,0%)**, 2.963 draws/q (+5,2%), frente 23,9 ms/q (**2.550 drenos/s, −23%**), trás 12,96 µs/draw, `1% low` 7,6 FPS. Sobras medidas: `not gequal` 1.498/s (515 novos + 983 polls), `not met` 1.065/s; `no queued release while compute was queued` 0–3/s (**retirada:** previsão de QMD na frente não se constrói).
- **`native_acquire_fences=quiet` (`224554`, 58..78 s, sd 7,6%):** 20,09 FPS, **49,8 / 47,8 / 60,4 ms (−2,0 ms média / −3,7 ms med)**; últimos 12 s (70..82 s) estáveis em 20,7 FPS e 60,9k draws/s (`1% low` 11,6 FPS).
- **`front_publish=back-idle` (`224731`, 50..70 s, sd 9,8%):** 21,28 FPS, **47,0 / 45,8 / 54,7 ms (−4,8 ms média / −5,7 ms med)**; `back_idle` agiu 16k–18k/s, cortando a pausa média da trás ociosa de 27,5 → 10,8 µs (sono 4% → 1%). Ressalva: janela automática ainda assentava (−19%, 678 quadros); 58..74 s fechou 22,2 FPS (`1% low` 11,4 FPS, 65,4k draws/s).
- **Decisão (Parte 1 em `inbox/coder.md`, classe mecânica):** virar os 3 padrões no `dev` (`front_publish=back-idle`, `acquire_answer=noted`, `native_acquire_fences=quiet`), mantendo `batch`, `drain` e `force` selecionáveis; atualizar `docs/env-switches.md` e `policy-harness` (`scenarios.py`). Antes do `main` permanecem devidos: revisão de `acquire_answer` (30.6), `acquire_answer=verify` no FE, conferência de imagem/FE/DK para `quiet` e A/B assentado de `back-idle`.
- **Estado (POL-FLIP, codador, 2026-11-19):** virados em `policy_registry.h` (`native_acquire_fences` 1→2, `acquire_answer` 0→1, `front_publish` 0→1); `force`, `drain` e `batch` continuam selecionáveis e o log diz a origem `default`. Testes e mutantes de `policy-harness` ajustados; `scenarios.py` não nomeia essas políticas e não mudou. Nenhuma lógica de política mudou.

### 30.11 Parecer do delta de C3-B3 sobre `8ac28570` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum.

- **Fechado:** `DecideWithoutDrain` (`puller.cpp:174-181`) lê a geração antes de `GpuToCpuAddress` e de novo depois dela e do teste do shim; `Decide` (`acquire_answer.h:391-397`) exige geração estável e igual nas duas leituras antes de `queued` **e** de `published`. A remap A→B atravessando a consulta, ou em andamento (geração par), cai em `MappingMoved`. Os ramos anteriores (`ReasonBeforeNotes`) só drenam, então não precisam da checagem. Não sobra ramo de resposta sem ela. Há um só chamador de `Decide` (`puller.cpp:165`).
- **[D] C3-D5:** a ordem de atribuição mudou: um acquire de outro espaço, com geração instável, agora conta `MappingMoved` em vez de `OtherSpace`. Só estatística; nada a fazer.
- **[D] C3-D6:** o `ChangeScope` só dá `release` na entrada (`map_generation.h` `Bump`); escritas da tabela depois da entrada podem subir sobre ela em CPU fraca. Herdado e declarado no cabeçalho (7.9-D22); x86 não é afetado. Alternativa: `fence(seq_cst)` na entrada, se houver porte ARM do host.
- **Fora do diff:** nada.

**Rodou:** só leitura (diff, `map_generation.h`, chamadores). **Não rodou:** frame-stats 388 casos, 70/70 mutantes e command-list-harness já relatados em 30.10 (a nuvem não tem `catch2`); Windows.

## 31. PD-2 E4e: tabelas de handle postadas em `render_thread=on` — desenho fechado (planejador, 2026-11-19; sobre `71204fc`)

- **Problema (verificado):** em `vk_graphics_pipeline.cpp`, `GraphicsPipeline::CaptureHandles` recusa `desc.buffer_source.enabled || desc.index_program != ~0U || desc.count >= 16`. Na partida de 29.18, isso causou **11.500 empréstimos/s** (`handle_tables`, >90% dos empréstimos), reduzindo o avanço de E sobre R para ~2 draws.
- **Mecanismo:**
  1. Em `src/video_core/render_view.h` (puro): estender `HandleCapture` (ou tipo irmão no mesmo header) para guardar, além das palavras soltas, capturas de **blocos de tabela** (para `Kind::CbufArray` e `Kind::Table`, indexados por `(stage, desc_index)` ou chave determinística de ordem no `for_each_stage`: `bytes`, `base`, `past_bound_bytes`, `valid`) e **registros únicos** (para `Kind::Record`: `outcome`, `tic`, `tsc`, `unbound`, `unbound_bank`, `unbound_source`, `index`, `base`, `size`). Adicionar novo `LendReason::HandleTableGpuModified` (antes de `HandleTables` ou no lugar quando o motivo é página modificada pela GPU) e seu nome em `LendReasonName`.
  2. Em `vk_graphics_pipeline.cpp` (`CaptureHandles`) e `vk_rasterizer.cpp` (`TryPostDraw`, em E **sem segurar mutex de cache** e antes de `BeginPrepare`):
     - `Kind::CbufArray` (`!buffer_source.enabled && count >= 16`): E valida limites/wrap e `!OverlapsSyncpointShim` (mesmas regras de `cbuf_handles`), lê o bloco com `CbufArrayRead::ReadBlock` para `slot.capture` e segue. Se não couber/overlaps shim, retorna `HandleTables` (empresta).
     - `Kind::Table` (`buffer_source.enabled && count > 0`): E valida `table_base` (`base`, `size`, `IsFullyMappedRange`); consulta sob `buffer_cache.mutex` (somente leitura, sem `DownloadMemory` nem `scheduler`) se algum subsegmento de `[base, base+source.size)` é `IsRegionGpuModified`. **Se limpo:** copia `span` bytes de `gpu_memory` para `slot.capture` e posta. **Se GPU-modified:** retorna `HandleTableGpuModified` (empresta pelo caminho seguro já existente — zero `DownloadMemory` em `TryPostDraw`, zero risco de `PD2-E4-B2`).
     - `Kind::Record` (`index_program != ~0U`): E avalia `index_program` pelos cbufs, lê `base`/`size` da raiz e resolve o registro único sem download; se a faixa do registro está mapeada e **não é GPU-modified** (`IsRegionGpuModified` sob `buffer_cache.mutex`), captura o resultado em `slot.capture` e posta; se for GPU-modified, empresta com `HandleTableGpuModified`.
  3. Em `ConfigureSplitImpl` (`RHalf`, em R): quando `RenderView::active_capture.capture` tem a entrada capturada para `Kind::CbufArray`, `Kind::Table` ou `Kind::Record`:
     - Em `CaptureUse::Read` (`render_thread=on`): R **não chama `download_table` nem lê `gpu_memory`**; consome os bytes/registro direto da captura, alimentando `buffer_texture_handles` e `single_record_handles` normalmente (exclusivos de R) e preservando todos os logs/contadores de elemento excluído/nulo.
     - Em `CaptureUse::Compare` (`render_thread=verify`): R compara os bytes/registro capturados contra a memória/resolução normal e conta qualquer diferença em `handle_diffs` ou ausência em `handle_misses` (ambos têm de ser 0).
- **Dono, thread e lifetime:** `slot.capture` vive em `PostedSlot` (reusado só após `WaitPlayed`); E escreve antes de `Post`, R só lê durante `PlayDraw`. `buffer_texture_handles` e `single_record_handles` do `GraphicsPipeline` são tocados só por R (tanto em `PlayDraw` quanto em `LendDraw`). `buffer_cache.mutex` é tomado em E **antes** de `BeginPrepare` e nunca em R.
- **Não muda:** caminho `render_thread=off` e `lent`; `DownloadMemory` de tabelas modificadas pela GPU (fica no caminho emprestado); invariantes `PD2-E4-B1..B8`.
- **Testes:** novos casos em `src/tests/video_core/render_view.cpp` (captura/leitura/comparação de `CbufArray`, `Table` e `Record`, hit/miss/diff, `HandleTableGpuModified` em `ClassifyKind`/`LendReasonName`) + mutantes correspondentes no script de mutantes de `render_view.h`; `frame-stats-harness` em O2/ASan/TSan; `msvc-check`.
- **Medidas e validação:** Windows Zelda sacada (`render_thread=verify`: `handle_misses == 0`, `handle_diffs == 0`; depois `render_thread=on`: `handle_tables` cai de ~11.500/s para perto de 0, e `HandleTableGpuModified` mostra se há tabelas dinâmicas na GPU).
- **Deixas do revisor:** nenhuma específica; preserva todas as guardas de E4.
- **Pare se:** algum caminho de `ConfigureSplitImpl` para tabela/record precisar de `buffer_cache` em R, ou se `IsRegionGpuModified` em `TryPostDraw` puder disparar `CatchUpRender` sob trava (`PD2-E4-B2`).

### 31.5 Parecer do delta de PD2-E4e-B1 (+D1) sobre `fe631626` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum.

- **Fechado:** `RenderView::CaptureCleanRange` (`render_view.h`) lê a geração (acquire), recusa geração aberta, roda prova e cópia na mesma janela e relê a geração depois da cópia; qualquer troca vira `HandleTables`. `CaptureHandles` usa o protocolo na tabela (raiz, `IsFullyMappedRange`, `gpu_modified`, `ReadBlockUnsafe`) e no registro (raiz e `ResolveSingleRecord`). Não há janela A limpa → B GPU-modified com bytes de B postados.
- **D1 (verificado):** o preparo do registro devolve `false` com `modified`, e `ResolveSingleRecord` sai em `RecordUnmapped` antes de ler palavra (`buffer_texture_record.h:165-166`); a tabela GPU-modified não chama a cópia. Os dois voltam como `HandleTableGpuModified`, sem leitura do jogo.
- **Reuso do slot:** a cópia que termina em `HandleTables` passa por `refuse()`, que faz `capture.Clear()`; o bloco já adicionado não sobra. Registro só é gravado depois de `Posted`.
- **[D] E4e-D3:** o preparo do registro que recusa com `modified` (D1) está na fiação de `vk_graphics_pipeline.cpp` e não tem harness (o relato 31.4 já diz). Só `render_thread=verify` no Windows (`handle misses`/`diffs` em 0) o cobre. Alternativa: extrair o lambda para função pura testável.
- **[D] E4e-D4:** as palavras do programa de índice do registro ficam fora da janela (leitura por palavra, como as soltas). Declarado em 31.4; sem caso em jogo.
- **Fora do diff:** nada.

**Rodou:** só leitura (diff, helper, `ResolveSingleRecord`, `refuse`). **Não rodou:** frame-stats 389 casos, 71/71 mutantes e msvc-check de 31.4 (sem `catch2` na nuvem); Windows.

## 32. PD-2 E5: contagem de `CatchUpRender` e operações fora de draw postadas — desenho fechado (planejador, 2026-11-19; sobre `71204fc`)

- **Problema (verificado):** em 29.18, com `render_thread=on`, E alcançou R **23.000 vezes/s** (~1.500/quadro: ~830 empréstimos + ~660 entradas fora de draw que chamam `CatchUpRender()` em `vk_rasterizer.cpp`, linhas 2302–3184). Mesmo zerando `handle_tables` (seção 31), ~660 catch-ups/quadro continuam barrando a sobreposição E/R.
- **Mecanismo (em commits separados: 4a diagnóstico, 4b pacotes E5 um por commit):**
  1. **Passo 4a (contagem por origem):** em `src/video_core/render_view.h`, adicionar `enum class CatchUpSite : std::uint8_t` (`Clear`, `WaitForIdle`, `Query`, `SignalFence`, `ReleaseFences`, `DispatchCompute`, `BlitCopy`, `MemoryInvalidate`, `BindChannel`, `LendDraw`, `DescriptorRoom`, `StorageScatter`, `Other`, `Count`) e `std::array<std::atomic<std::uint64_t>, Count> catch_up_sites` em `CheckCounters`, impresso na linha `Render thread` (só quando `BackStats::Enabled()` e `render_thread_on`, omitindo zeros). `CatchUpRender(CatchUpSite site)` contabiliza apenas quando `!render_thread->CaughtUp()` (isto é, quando realmente parou E por R atrasada).
  2. **Passo 4b (pacotes fora de draw no `Channel` de `RenderThread`):** estender `PostedSlot` em `vk_rasterizer.cpp` com um `enum class PacketKind` (`Draw`, `WaitForIdle`, `Clear`, `SignalFence`, `Query`) compartilhando o mesmo anel de slots e o mesmo protocolo de ordem (`ApplyViewUpdate`, `SubmitGate`, `CappedTicks`, `MaybeSubmitAfterPlay`, `RenderCap::Played`):
     - **`WaitForIdle`:** E preenche o slot `WaitForIdle` (sem segurar trava), posta para R; R chama `query_cache.NotifyWFI()`, `scheduler.RequestOutsideRenderPassOperationContext()` e grava a barreira/evento no `scheduler` em ordem exata com os draws anteriores.
     - **`Clear`:** E sincroniza o `ViewUpdate` (como no draw) e captura os parâmetros de clear (`clear_count`, `clear_surface`, etc.); se o clear não precisa de `buffer_cache` nem de fallback de leitura de CPU, posta para R, que executa o clear sob `texture_cache.mutex` usando `RenderEngine()` (`view_engine`); casos especiais mantêm `CatchUpRender(CatchUpSite::Clear)`.
     - **`SignalFenceCoalesced` / `SignalFenceCoalescedDeferred`:** quando `render_thread_on` e o chamador é E, empacota o callback e posta para R chamar `fence_manager.SignalFenceCoalesced*` no ponto exato do stream (sem parar E). `SignalFence` não-coalescido, `SyncOperation`, `ReleaseFences` e `PendingFenceWork` mantêm `CatchUpRender`.
     - **`Query` (assíncrona — `CounterReport` / `Query` sem leitura síncrona em E):** se a query não depende de `buffer_cache` nem lê resultado na hora em E, posta para R gravar em ordem no `query_cache` / `scheduler`; qualquer query que toque `buffer_cache` ou `Sync` mantém `CatchUpRender(CatchUpSite::Query)`.
- **Dono, thread e lifetime:** mesmo anel `PostedSlot` e mesma propriedade de E4: E escreve o slot livre (`WaitPlayed` se cheio) e chama `Post`; R executa em FIFO estrita e avança `played`. Nenhum pacote E5 toma `buffer_cache.mutex` em R.
- **Não muda:** semântica de `render_thread=off/lent/verify`; todos os invariantes `PD2-E4-B1..B8` (`SubmitGate`, `CappedTicks`, `RenderCap`, `CheckThirdThread`).
- **Testes:** novos casos em `src/tests/video_core/render_view.cpp` e `src/tests/video_core/render_thread.cpp` (contagem por `CatchUpSite`, fila mista `Draw` + pacotes não-draw mantendo ordem FIFO, `SubmitGate` e `CappedTicks`); mutantes novos em `render-thread-mutants.py` (0 sobreviventes nos 60+ mutantes); `frame-stats-harness` em O2/ASan/TSan; `msvc-check`.
- **Medidas e validação:** Windows Zelda sacada com `render_thread=on` (`EDEN_BACK_THREAD_STATS=1`): conferir que `CatchUpSite` cai drasticamente, todos os alarmes ficam em 0 (`owner_third`, `e_wait_holding_lock`, `waits_without_cap`, `two_threads`) e medir FPS contra `render_thread=off` no mesmo build.
- **Deixas do revisor:** nenhuma específica.
- **Pare se:** algum dos 4 chamadores (`Clear`, `WaitForIdle`, `SignalFenceCoalesced*`, `Query`) tiver dependência oculta em `buffer_cache.mutex` ou na fila de `CoreTiming`/`memory_manager` em E que exija execução síncrona — nesse caso, mantenha `CatchUpRender(site)` para aquele caso, registre o porquê e siga com os demais.

### 32.9 Parecer do delta de PD2-E5-B3 e B4' sobre `eec58a2` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. Fecha o lote de PD2-E5.

- **B3 e B4' fechados:** `TryReserveClear`/`TryReserveDraw` (via `TryReserveStep`) exigem `packets`, `slices` e `bank_slots` acima de `Margin` (`render_view.h`); com isso o `PrepareCounter` de R em `PlayDraw` (`vk_rasterizer.cpp:1759`) e em `ClearOn` (2158) nunca vê `InFlight() == MaxPackets` nem `Slices() == MaxSlices` (`sample_segments.h:420-427`) nem banco fechado com o próximo ocupado (`vk_query_cache.cpp:247-259`). Draw não gasta o pacote que um relatório reservou, porque não sela. A reserva fica em `TryPostDraw` depois do último `CatchUpRender` e antes de escrever no slot (`vk_rasterizer.cpp:1470`), e a recusa devolve o empréstimo, cuja entrada refresca o orçamento mesmo com R alcançada (`CatchUpRender`, 1192-1193). `OnDrawPosted` saiu sem restar chamador (grep). Os casos de `render_view.cpp:875-923` cobrem anel, passo, relatórios e banco para os quatro tipos.
- **[D] E5-D5:** o foto é tirada no começo do `CatchUpRender`, antes da operação que E roda em seguida (empréstimo de draw, clear, relatório ou reset em E, cada uma com `PrepareCounter`/`WriteCounter` e talvez selo). O que ela gasta no contador não está no orçamento até o próximo alcance; `Margin = 1` absorve um passo, um banco ou um pacote, não dois (relatório em E com `ReportsFull` e `TailCrosses` sela duas vezes, `PrepareReport`). Hipótese, sem caso em jogo; o alarme `samples drains in a posted packet` a pegaria. Alternativa: renovar a foto depois da operação em E, ou `Margin = 2`.
- **[D] E5-D6:** `TryReserveReset` exige `packets > Margin`, que o reset em R não usa (`ResetTail` não sela com `slices > Margin`; `Discard` e `Zeroed` não selam). Custo: recusa a mais com o anel quase cheio; o teste `render_view.cpp:910` fixa isso. Alternativa: tirar a checagem, ou deixá-la como folga declarada.
- **[D] E5-D7:** `SamplesPostBudget::Invalidate` não tem chamador (o arranque é coberto por `valid = false`). Apagar ou chamar na troca de canal.
- **[D] E5-D8 (medida):** o custo em FPS de "~1 empréstimo a cada 255 draws" é do relato 32.7, não medido; a bateria Windows de 32.8 diz `run on E for samples room` baixo e é onde isso se confere (um passo e um slot por draw postado, mesmo sem abrir fatia, é pessimista).
- **Fora do diff:** nada. O erro de 32.5 (B4 sobre `PlayDraw`) já está retirado em 32.6.

**Rodou:** só leitura (diff `eec58a2`, `TryPostDraw`, `CatchUpRender`, `PlayDraw`, `Prepare`, `PrepareCounter`, casos de `render_view.cpp`). **Não rodou:** frame-stats 391, 92/92 mutantes e `msvc-check` (relato 32.8; `vk_rasterizer.cpp` fica sem compilar na nuvem), MSVC e jogo.

### 32.10 Rodada Windows `db6007d` (planejador, 2026-11-19; Zelda sacada, 2 partidas, `perf_report.py`)

- **Base** (`20261119-182243_Main_base_db6007d.txt`, janela 58..78 s, 446 quadros, 2923 draws/q): **22,34 FPS** (média 44,8 ms, mediana 44,5 ms, p95 49,8 ms, sd 1,3%), back busy 77,7% (34,8 ms/q), front esperando back 46,5%.
- **Combo `render_thread=on + gpu_thread_placement=pin + guest_counter_read=inline`** (`20261119-182426_Main_custom_db6007d.txt`, janela 54..78 s, 492 quadros): **20,53 FPS** (média 48,7 ms, mediana 48,1 ms, p95 52,8 ms, `>100 ms: 0/min` na janela), subindo +1,26 FPS vs `19e4854` (19,27 FPS).
- **Verificado no log:**
  1. `ResetCounter` postado funcionou: `counter resets posted 53031/s`, `counter reports posted 53783/s`, `draws posted 58149/s`, `run on E for samples room 1108/s`.
  2. **Alarmes de contrato zerados:** `samples drains in a posted packet = 0` (`E5-D5` não disparou), `on E 0`, `on R 0`, `draws off R 0`, `cache lock 0`, `cap 0`, `handle misses 0`, `read ahead 0`; `counter reads 0/s` em todos os cores (`inline` ok).
  3. **Próximo gargalo de `render_thread=on`:** ainda há **`E caught R up by entry: query 26006/s`** (R fica 67,1% ociosa) — os únicos chamadores restantes de `CatchUpSite::Query` são `AccelerateConditionalRendering()` (`vk_rasterizer.cpp:3258`) e `Query` não-samples.
  4. **Alarme real capturado (`third thread = 18` em jogo + shutdown):** `FlushDeferredClear` chamado por `CPUCore_3` (em `OnCPUWrite` durante carga) e `EmuControlThread` (no shutdown) fora de E/R (`texture_cache.h:885, 3270`).
- **Perfil de CPU `db6007dc4f-Ocarina.json` (15,46 s, `on+pin+inline`, `EDEN_BACK_THREAD_STATS=1`; `GPUBack` = 81,2% de 1 núcleo, `GPURender` = 67,5% sendo 48,4% spin em `Loop`):**
  - E descarregou ~30% de trabalho para R, mas devolveu **~32,7% de `GPUBack`** em overhead próprio de `render_thread=on`:
    1. **`Channel<64>::Park` = 22,53% da `GPUBack`:** `AccelerateConditionalRendering` **9,21%** (`Park` 8,23%), `LendDraw` (mesh) **3,74%** (`Park` 3,35%), `ResetCounter` (estouro de `samples_budget`) **3,08%** (`Park` 3,03%), `TryPostQuery` → `BeginPostedPacket` → `WaitPlayed` (anel de 64 cheio) **3,10%** (`Park` 2,99%), `FragmentBarrier` **2,56%** (`Park` 2,48%), `AccelerateInlineToMemory` **2,97%**.
    2. **Empacotamento/cópia por pacote = ~10,2% da `GPUBack`:** `RenderViewState::Fill` + `RenderView::Pack<3584>` (**~5,7%**, rodando até em `EndPostedPacket` de `ResetCounter` e `Query`, 106k/s, e em `CatchUpRender` de `Inline`) + `CaptureHandles` (**4,50%**, incluindo `vector::resize` 1,25%).
  - **Fora de `render_thread=on`:** `BackLoopImpl` self 10,66%, `RtlReleaseSRWLockExclusive` 6,07%, lado buffers em E 22,4%, `FrontRunMacro` alocando heap (`malloc`/`free` ~6,1% da `GPU`), e `CPUCore_0` (94,2%) com 15,2% em `slow reads` de páginas cached não GPU-modified (6,6–9,5M/s).
- **Releitura do perfil e do log (planejador, 2026-11-19; sobre `a131843`):**
  - **Retirada:** "anel `Channel<64>` cheio, subir para 256 zera"; o log dá `full 0/s` e high-water 63–64: a espera é a do slot de payload (`BeginPostedPacket`, `WaitPlayed(number - slots.size())`), e cada slot tem ≥18 KB (`ViewUpdate::words`). Vira experimento medido (128/256), não ganho certo.
  - **Retirada:** "`RtlReleaseSRWLockExclusive` 6,07% é `buffer_cache.mutex`, vale para a base"; 5,58 vêm de `StagingBufferPool::Request` → `_Mtx_unlock`, e o `SharedGuard` só trava com `render_thread=on` (`render_thread.h` `SharedGuard::Lock`): overhead do modo, total ~38% de `GPUBack`.
  - **Retirada:** "`BackLoopImpl` self é custo"; é o E girando à espera do front (`gpu_split.cpp`, 8192 spins; log `back idle 20%`). Com o `Park` 22,5%, ~1/3 da CPU do E é espera.
  - **Retirada:** "`Fill` em Reset/Query é desperdício puro"; `Fill` é delta (`PackAtDraw` limpa `written`): pular só adia os pares; e `PlayOutsideDraw` aplica a view antes do report. "`FragmentBarrier` grava um barrier": chama `RequestOutsideRenderPassOperationContext` (fecha o render pass).
  - **Retirada:** projeção 28–32 FPS; cortar 25% do E inteiro no caminho crítico dá ~25,6 FPS. As esperas não somam: ACR ~2,7 µs por catch-up, `FragmentBarrier` ~15 µs, budget ~22 µs, mesh ~21 µs; com 31,6k catch-ups/s em 165k pacotes/s, tirar um ponto move a espera para o próximo (hipótese). Os 2.604 drains/s do front também expõem o atraso de R.
  - **Fora da conta (medido no perfil):** R está no caminho crítico (~16 ms/quadro): decodificar tabelas 3,3%, `CompactTextureTable::Build` 2,6%, `PushImageDescriptors` 4,8%, cópia dos bytes capturados 1,28% (dupla com `CaptureHandles`), `CounterReportAt` com heap ~1,3%. Sonda: `NoteHandleTableBytes` 1,85% de R só com stats. ACR (`query_cache.h` `AccelerateHostConditionalRendering`) só precisa do cache nos modos condicionais; `True`/`False` ou override ≠ `UseRenderEnable` dispensam catch-up (falta contador por modo). O combo mistura três chaves: os −1,8 FPS não são só do `render_thread`.

### 32.11 Desenho: `PD2-E5-T1` (`FlushDeferredClear` 3ª thread), `PD2-E5-A1` (contador ACR por modo) e `PD2-E5-A2` (caminho rápido ACR não-condicional) (planejador, 2026-11-19; classe: contrato)

Três itens independentes (1 commit compilável por item; desenho vai ao revisor antes de codar).

#### 1. `PD2-E5-T1` — Eliminar `FlushDeferredClear` por 3ª thread (`owner_third` = 0 por contrato)
- **Problema (verificado em `db6007d`, `vk_rasterizer.cpp:3077`, `texture_cache.h:1061, 3191, 3270`):** `RasterizerVulkan::UnmapMemory` roda em `CPUCore_*` (durante carga) e `EmuControlThread` (no shutdown); chama `texture_cache.UnmapMemory` → `DeleteImage` → `RemoveFramebuffers` → `runtime.FlushDeferredClear()` → `scheduler.FlushDeferredClear()` concorrentemente com E/R (violação real de dono único do `Scheduler`, `third thread = 18` em jogo + >1.024 no shutdown).
- **Contrato e invariante (`src/video_core/texture_cache/texture_cache_base.h`, `texture_cache.h`):**
  1. `TextureCache<P>` ganha `std::vector<FramebufferId> pending_framebuffer_removals;` (protegido por `texture_cache.mutex`, já segurado por todo chamador) e `void DrainPendingFramebufferRemovals()`: se vazio retorna em 1 check sem tocar no scheduler; senão chama `runtime.FlushDeferredClear()`, move cada `slot_framebuffers[fb_id]` para `sentenced_framebuffers` e limpa o vetor.
  2. `DrainPendingFramebufferRemovals()` é chamado (sempre sob `texture_cache.mutex`, na thread dona do scheduler): no início de `GetFramebufferId` (antes de `slot_framebuffers.insert`), no início de `TickFrame()` (**antes** de `sentenced_images.Tick()`, `sentenced_framebuffers.Tick()` e `sentenced_image_view.Tick()`), e em `RemoveFramebuffers(..., /*flush_deferred_clear=*/true)`.
  3. `RemoveFramebuffers(std::span<const ImageViewId> removed_views, bool flush_deferred_clear = true)` e `DeleteImage(ImageId, bool flush_deferred_clear = true)`:
     - `flush_deferred_clear == true` (E/R): drena pendentes + `runtime.FlushDeferredClear()` + move para `sentenced_framebuffers`, como hoje.
     - `flush_deferred_clear == false` (chamado **somente** por `TextureCache::UnmapMemory`): **não** chama `runtime.FlushDeferredClear()`, apaga a entrada do mapa `framebuffers` (`framebuffers.erase(it)` e limpa `last_framebuffer_id`), e empurra `framebuffer_id` em `pending_framebuffer_removals` deixando o objeto `Framebuffer` vivo no seu slot em `slot_framebuffers`.
  4. **Segurança provada:** `UnmapMemory` nunca chama `slot_framebuffers.insert(...)` (não realoca `SlotVector::values`); `Framebuffer` (`vk_texture_cache.h:254-340`) guarda apenas handles Vulkan (`vk::Framebuffer`, `VkRenderPass`, `std::array<VkImage, 9>`) e `runtime_ptr` (nenhum ponteiro `Image*`/`ImageView*`); `sentenced_images`/`sentenced_image_view` mantêm os `VkImage`/`VkImageView` e `resolve_shadows` vivos até `TickFrame()`, que drena `pending_framebuffer_removals` (chamando `FlushDeferredClear()`) **antes** de `sentenced_*.Tick()`. No shutdown (`~TextureCache`), `pending_framebuffer_removals` é descartado sem tocar no scheduler.
  5. **Modelo puro + teste:** extrair o plano de remoção (`PendingRemovalPlan` em `render_view.h` ou pequeno cabeçalho puro) + testes em `frame-stats-harness` cobrindo remoção por 3ª thread sem flush, dreno antes do `Tick` de sentenciados, e ausência de duplicata se `GetFramebufferId` drenar antes de `TickFrame`.

#### 2. `PD2-E5-A1` — Contador barato de `AccelerateConditionalRendering` por modo
- **Problema:** `db6007d` mostrou 26.006/s `CatchUpSite::Query` (ACR 9,21% de `GPUBack`), sem saber quanto é `True`/`False`/override vs `Conditional`/`IfEqual`/`IfNotEqual`.
- **Mecanismo (`src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_rasterizer.cpp`, `src/video_core/back_thread_stats.cpp`):**
  - Em `RenderView::CheckCounters`, 6 contadores `std::atomic<u64>` para ACR: `acr_override`, `acr_true`, `acr_false`, `acr_conditional`, `acr_compare_values`, `acr_fast_posted` (e `acr_fast_skipped` quando `!hcr_may_be_active`), incrementados **somente quando `BackStats::Enabled()`** (zero custo com stats desligado).
  - Impressos na linha `Render thread` (nível `basic`, junto de `E caught R up by entry`, apenas quando `render_thread_on` ou soma > 0).

#### 3. `PD2-E5-A2` — Caminho rápido de `AccelerateConditionalRendering` nos modos não-condicionais (`render_thread=on`)
- **Base verificada (`query_cache.h:508-525`, `maxwell_3d.cpp:787-810`, `vk_query_cache.cpp:1371-1388`):**
  - Quando `render_enable_override != UseRenderEnable` ou `render_enable.mode` é `True`/`False`: `AccelerateHostConditionalRendering` não consulta `cached_queries`, não chama `NotifyWFI()`, não lê memória do jogo (nem `ProcessQueryCondition` lê após receber `false`): apenas chama `EndHostConditionalRendering()` (que grava `vkCmdEndConditionalRenderingEXT` se `hcr_is_set && is_hcr_running` e zera `impl->hcr_*`) e retorna `false`.
  - Os únicos lugares que ligam `hcr_is_set = true` no repositório são `HostConditionalRenderingCompareValueImpl` e `HostConditionalRenderingCompareBCImpl` (`vk_query_cache.cpp:1426, 1456`), ambos alcançados exclusivamente pelo ramo condicional de `AccelerateHostConditionalRendering`.
- **Contrato (`src/video_core/render_view.h`, `src/video_core/renderer_vulkan/vk_rasterizer.{h,cpp}`):**
  1. Novo `PacketKind::EndConditionalRendering` em `render_view.h`. Em `PlayOutsideDraw`: `case RV::PacketKind::EndConditionalRendering: query_cache_runtime.EndHostConditionalRendering(); break;`. Não toca em `SamplesStreamer` nem em `buffer_cache.mutex` (não consome `samples_budget`).
  2. Novo `bool hcr_may_be_active{false};` em `RasterizerVulkan` (dono exclusivo: E). Função pura `ClassifyAcr(override_mode, render_mode, hcr_may_be_active)` em `render_view.h` devolve `{SlowCatchUp, FastSkipNoOp, FastPostEnd}`:
     - Modo condicional (`Conditional`/`IfEqual`/`IfNotEqual`) ou modo desconhecido: `SlowCatchUp`.
     - Modo não-condicional (`override != UseRenderEnable`, `True` ou `False`): se `!hcr_may_be_active` → `FastSkipNoOp`; se `hcr_may_be_active` → `FastPostEnd`.
  3. Em `RasterizerVulkan::AccelerateConditionalRendering()`:
     - Sob `render_thread_on`:
       - `FastSkipNoOp`: retorna `false` direto (sem `CatchUpRender`, sem `FlushCaching`, sem pacote).
       - `FastPostEnd`: se `PostedSlot* slot = BeginPostedPacket()` for não-nulo, grava `slot->kind = PacketKind::EndConditionalRendering`, chama `EndPostedPacket(*slot)`, faz `hcr_may_be_active = false`, e retorna `false` (sem `CatchUpRender` nem `FlushCaching`). Se `BeginPostedPacket()` retornar `nullptr` (fora de E ou sem canal), cai no `SlowCatchUp`.
     - `SlowCatchUp` (ou `!render_thread_on`): executa `CatchUpRender(CatchUpSite::Query)`, `gpu_memory->FlushCaching()`, `const bool active = query_cache.AccelerateHostConditionalRendering();`, atualiza `hcr_may_be_active = active || is_unknown_mode` (conservador para modo desconhecido) e retorna `active`.
  4. **Verificação na nuvem:** testes em `src/tests/video_core/render_view.cpp` (O2, ASan+UBSan, TSan) e mutantes em `tools/frame-stats-harness/render-view-mutants.py` cobrindo todas as combinações de `ClassifyAcr` (inclusive modo desconhecido → `SlowCatchUp`) e `PendingRemovalPlan` (0 sobreviventes); `sh tools/msvc-check/run.sh <base>` com 0 achados; Windows A/B sem stats (C-00) e com stats (confirmando `third thread = 0` e distribuição de ACR por modo).

### 32.12 Parecer do desenho `32.11` (`PD2-E5-T1`, `A1`, `A2`) sobre `63ed37a1` (revisor, 2026-11-19)

**Veredito:** bloqueado. [B] abertos: `PD2-E5-T1-B1`. `A1` e `A2` aprovados.

- **[B] PD2-E5-T1-B1:** 32.11 item 1.3 dá a `DeleteImage` a assinatura `(ImageId, bool flush_deferred_clear = true)`, mas
  o segundo parâmetro já existe e é outro: `DeleteImage(ImageId, bool immediate_delete = false)` (`texture_cache_base.h:505`),
  usado pelo coletor com valor (`texture_cache.h:204`). Lido ao pé da letra, o `bool` do coletor passa a significar
  "flush" (compila sem aviso): as imagens do coletor deixam de ser apagadas na hora e a remoção de framebuffer do
  coletor, em E, vira adiada. Fecha quando: o desenho põe a escolha num tipo próprio (por exemplo
  `enum class FramebufferRemoval { Flush, Defer }`) depois de `immediate_delete`, ou num caminho só do `UnmapMemory`, e
  diz que a chamada de `texture_cache.h:204` não muda.
- **[D] T1-D1:** a 32.10 atribui o `CPUCore_3` a `OnCPUWrite`; o único caminho de CPU até `RemoveFramebuffers` é
  `UnmapMemory` (`OnCPUWrite` → `WriteMemory` não apaga imagem; os outros `DeleteImage` estão em draw, coletor e
  `TickFrame`). O desenho está certo; o texto da 32.10 não. Se `third thread` não for a 0 no Windows, a fonte é outra.
- **[D] T1-D2:** o efeito é maior que o alarme e vale também para a base: `deferred_clear` guarda `const Framebuffer*`
  (`vk_scheduler.h:501`), e a 3ª thread hoje move o objeto do slot enquanto E ou R podem ter o ponteiro de
  `GetFramebuffer`. Manter o objeto no slot até o dreno fecha isso também. Por mudar a base, entra no A/B da base.
- **[D] T1-D3:** o `PendingRemovalPlan` não pertence a `render_view.h` (é estado do texture cache); um cabeçalho em
  `texture_cache/`. Fora do diff: `RemoveFramebuffers` move o objeto mas nunca apaga o slot (`texture_cache.h:3280`),
  preexistente; o dreno herda isso.
- **[D] A1-D1:** "custo zero com stats desligado" é uma leitura de `BackStats::Enabled()` por ACR (26k/s); diga assim
  (`AGENTS.md` 5.10). O texto conta 6 contadores e lista 7.
- **[D] A2-D1 (verificado):** `hcr_is_set` só liga em `CompareValueImpl`/`CompareBCImpl` (`vk_query_cache.cpp:1426, 1456`),
  e todo `false` de `CompareValue(s)` sai por `EndHostConditionalRendering` ou por extensão ausente; logo `false` ⇒ HCR
  desligado. O inverso não vale: há `return true` depois de `End` (Intel sem GPU alta e o fim de `CompareValues`), então
  `hcr_may_be_active` fica `true` sem HCR e o próximo não-condicional posta um `End` à toa (seguro). O modo
  desconhecido sai por `default: return false` sem `End` (`query_cache.h:542`): o `|| is_unknown_mode` é necessário. O
  teste de `ClassifyAcr` deve cobrir "ativo sem HCR".
- **[D] A2-D2:** o ACR também roda na thread do front quando ela retoma os métodos; o dono de `hcr_may_be_active` é quem
  executa os métodos (passagem ordenada pelo `AdoptLender`), não "E". O `BeginPostedPacket` nulo fora de E já cai no
  `SlowCatchUp`, que reescreve o campo.
- **[D] A2-D3:** pular `FlushCaching` nos modos não condicionais não muda nada visível: `ProcessQueryCondition` não lê
  memória nesses modos, e o draw faz o próprio `FlushCaching` (`vk_rasterizer.cpp:963, 1439`).

Conferido: `UnmapMemory` sob `texture_cache.mutex` (`vk_rasterizer.cpp:3081`); `GetFramebuffer` em E e R sob o mesmo
mutex (`vk_rasterizer.cpp:2097, 2166`; `PlayDraw`); `TickFrame` com `CatchUpRender` antes do texture cache
(`vk_rasterizer.cpp` `TickFrame`), então o dreno no início dele roda com R parado; `End` postado na ordem do fluxo.
**Rodou:** só leitura. **Não rodou:** harness, mutantes, `msvc-check` (sem diff).

## 34. Colocação das threads da GPU (`gpu_thread_placement`) e relógio inline no JIT (`CNTPCT`) (planejador, 2026-11-19; sobre `71204fc`)

- **34.1 `gpu_thread_placement=off|pin` (Parte 5, classe localizada, padrão `off` até medir no Windows):**
  - **Problema:** em todos os logs do Zelda, o núcleo 0 do jogo gira a 100% em spin-wait (`counter reads` + `slow reads` 6–7M/s) disputando o escalonador com `GPU`, `GPUBack` e `RenderThread`. A referência (`findings.md`, Fritchii `bcb57076`) ganhou ~4 FPS e muito em estabilidade fixando threads da GPU em núcleos físicos no Windows.
  - **Mecanismo:** cabeçalho puro `src/video_core/gpu_thread_placement.h` que, dado o número de núcleos lógicos/físicos (ou pares SMT) e os papéis (`Front`, `Back`, `Render`), calcula máscaras de afinidade determinísticas evitando o núcleo 0 quando houver ≥4 núcleos físicos (sem `if` por jogo; degrada limpo em CPUs pequenas). Política L4 `gpu_thread_placement=off|pin` (padrão `off`), registrada em `docs/env-switches.md`, aplicada na inicialização das threads no Windows (`SetThreadAffinityMask` / `SetThreadSelectedCpuSets`) com linha de log dizendo as máscaras efetivas ou o motivo do fallback (nunca falha em silêncio). Testes + mutantes no cabeçalho puro e em `policy-harness`.
- **34.2 Relógio `CNTPCT` inline no Dynarmic x86_64 (Parte 6, classe localizada, padrão segue `plain`):**
  - **Problema (medido em `71204fc`):** o Core 0 faz **5,6–7,1 milhões/s** de callbacks `GetCNTPCT` (`Guest callbacks by core`).
  - **Mecanismo:** adicionar valor `inline` à política já existente `guest_counter_read=plain|fenced|inline` (padrão permanece `plain` até A/B no Windows; `plain` e `fenced` continuam selecionáveis). Quando `inline` está ativo em x86_64 e o relógio do `CoreTiming` é monotônico linear sobre `rdtsc`, emitir o `rdtsc` + conversão linear diretamente no backend x86_64 do Dynarmic sem sair para `GetCNTPCT` (ou usar o caminho `plain` com log claro se a arquitetura/relógio não suportar). Atualizar `docs/env-switches.md`, testes de política e testes unitários da fórmula de conversão/guarda. Bônus de diagnóstico no relato: apontar no código por que o Core 0 dispara 6–7 milhões/s de `slow reads` em `cached pages` (0 GPU-modified), sem mudar `page_table` neste item.

### 34.3 Relato: `gpu_thread_placement=off|pin` (codador, 2026-11-19; `746d747..86f8346`)

```text
Item: GPU-AFFINITY. Commits: `746d747..86f8346` (2). Relato: `draw-path-plan.md` 34.3.
Harnesses: policy-harness: 100 casos, O2 e ASan+UBSan, mais os processos de `scenarios.py`.
Mutações: 12 de 12 novas derrubadas por asserção (registro e plano); bateria inteira parada em 8 de 287 (~3 h, acima do teto).
msvc-check: 9 checked, 0 finding(s). O ramo `_WIN32` só foi conferido com MinGW (`-fsyntax-only`).
Não compilou na nuvem: `gpu_thread_placement.cpp` no MSVC.
Só o Windows confirma: com `pin`, a linha `[Policy] gpu_thread_placement=pin` com as máscaras e uma linha por thread fixada; FPS e cauda contra `off`.
Custo esperado: nenhum caminho por draw; uma chamada por início de thread.
Lacunas locais decididas: núcleos do jogo no complemento (usuário, 2026-11-19); núcleo da render só com `render_thread` ligado; mínimo de 2 núcleos para o jogo.
Parei por: fim da entrega.
```

- **Desvio (usuário):** `pin` também tira os 6 núcleos do jogo dos núcleos da GPU, como a referência.
- **Diferença da referência:** o jogo fica com o complemento inteiro, eficiência incluída; sem a escolha por L3 (X3D).

### 34.4 Relato: `guest_counter_read=inline`, o `CNTPCT` no bloco do JIT x86-64 (codador, 2026-11-19; `bdee3a1..59b8855`)

```text
Item: JIT-CLOCK. Commits: `bdee3a1..59b8855` (2). Relato: `draw-path-plan.md` 34.4.
Harnesses: policy-harness: 102 casos / 2.066 asserções, O2 e ASan+UBSan, mais `scenarios.py`; JIT real: programa descartável (não versionado) sobre `libdynarmic.a` compilada na nuvem, 6 de 6 rodadas.
Mutações: 15 de 15 derrubadas por asserção (política e modelo); no emissor, 1 mutação à mão (sem o `div`) derrubada pelo programa do JIT.
msvc-check: 6 checked, 3 not checked (includes do Dynarmic), 0 finding(s); os 3 compilados à parte com clang `-fsyntax-only`, sem erro.
Não compilou na nuvem: o projeto inteiro no MSVC.
Só o Windows confirma: com `EDEN_POLICY=guest_counter_read=inline`, a linha `[Policy] guest_counter_read=inline` e `counter reads` do núcleo 0 perto de 0 em `Guest callbacks by core`; jogo e tempo normais; FPS contra `plain`.
Custo esperado: com `inline`, `rdtsc`, uma carga e duas ou três multiplicações (e um `div` na ABI nativa) por leitura no lugar do callback; com `plain`/`fenced`, nada; uma carga de `Settings` por `Advance`.
Lacunas locais decididas: palavra atômica no `CoreTiming` em vez de ler a escala no JIT; `sync_core_speed` recusa na criação do JIT; caminho lento por `call` a um trecho (alinhamento dos fallbacks de memória); só A64 (A32 fica `plain`).
Parei por: fim da entrega.
```

- **Exato, verificado:** com escala 1, o `plain` é `high64(tsc · F)` e, na ABI nativa, `(t / C) · f + (t % C) · f / C`, que é `floor(t · f / C)`; o bloco faz `mul` de 128 bits e `div` (teste contra o `plain` em 5 frequências e nas duas ABIs; JIT real dentro da janela de `rdtsc`).
- **Deixa declarada:** mudar o multiplicador de clock com o jogo rodando chega às leituras inline no próximo `Advance` do `CoreTiming`.
- **Diagnóstico (leitura, sem mudar `page_table`):** com `use_reactive_flushing`, a página que o buffer cache marca como cacheada perde a permissão de leitura no fastmem (`core/memory.cpp` `RasterizerMarkRegionCached`) e o ponteiro na tabela (`MarkRasterizerCached`); toda leitura do jogo ali vira `MemoryRead` (`arm_dynarmic_64.cpp`, `GuestReadScope`) → `GetPointerImpl` → `HandleRasterizerDownload` → `OnCPURead`, mesmo sem nada escrito pela GPU. Os 6–7 milhões/s do núcleo 0 são o laço de espera lendo uma palavra numa página assim (hipótese sobre qual palavra; o RF do quadro já mediu que desligar `use_reactive_flushing` piora e quebra a imagem).

### 34.5 Parecer do diff de GPU-AFFINITY e JIT-CLOCK sobre `cd6245c7` (revisor, 2026-11-19)

**Veredito:** aprovado. [B] abertos: nenhum. Os dois modos seguem opt-in.

- **[D] AFF-D1** — As máscaras são planejadas para o grupo 0 e reservam um núcleo para GPUBack mesmo
  quando o split não inicia. A aplicação por thread pode falhar conforme as restrições do processo
  ou do grupo. `PinCurrentThread` loga a máscara aplicada ou o erro. Confira as linhas por papel e a
  cauda no Windows com e sem pin antes de considerar promoção.
- **[D] JCLK-D1** — `CoreTiming::Advance` executa `NoteGuestCounterScale` também em `plain` e
  `fenced`. A atualização lê `cpu_clock`, consulta `sync_core_speed` quando a escala é normal
  e grava o atômico a cada passagem. É custo fora do draw, sem medida. A configuração da escala entre
  dois `Advance` continua sendo o limite declarado em 34.4.
- **[D] JCLK-D2** — A sonda descartável do JIT em 34.4 verificou o emissor real, incluindo a mutação
  sem `div`. A suíte versionada cobre o modelo puro. Guardar a sonda permitiria repetir a verificação
  da ABI e do fallback numa mudança futura do emissor.
- **Fora do diff:** nenhum bloqueante independente encontrado.

**Rodou:** leitura da topologia e aplicação Win32, da seleção da ABI e escala, do `mul/div` e do
thunk de fallback de CNTPCT. **Não rodou:** baterias, mutações e sonda já relatadas em 34.3/34.4,
MSVC real, afinidade no Windows e A/B em jogo.

### 34.6 Decisão das deixas de 34.5 (planejador, 2026-11-19)

- `AFF-D1` fica para conferência do log e da cauda no Windows; `JCLK-D1` (`NoteGuestCounterScale` em `Advance` fora do draw) fica como deixa até A/B indicar custo; `JCLK-D2` (versionar a sonda do emissor JIT) fica como deixa opcional sem travar a fila de FPS.

