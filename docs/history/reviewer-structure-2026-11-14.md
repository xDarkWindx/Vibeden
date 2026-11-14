# Revisão estrutural da faixa acumulada (revisor, 2026-11-14)

Pedido do usuário: agrupar os cerca de mil commits em lotes intimamente relacionados e revisar as estruturas, sem uma
rodada por commit. **Faixa fixada: `8c35f3f..9fb206d`**, 1.174 commits. O `dev` foi atualizado por avanço direto antes da
leitura; `9fb206d` já inclui R1–R5/R7 e os quatro reparos pedidos no parecer anterior (`c6fb0b1`). A revisão anterior
era a fila da caixa, não esta faixa inteira. Este registro amplia a cobertura sem substituir os pareceres anteriores.

## 1. Inventário e método

(Verificado pelo git) **459 commits tocam `src/` ou `tools/`; 333 tocam `src/` fora dos testes.** Os outros 715 não tocam
essas duas pastas (documentos, evidências e metadados). A faixa inteira muda 774 arquivos; `src/` e `tools/` mudam
**520: 271 de produto/build, 53 de testes e 196 de ferramentas**. A contagem consolidada de 520 corrige o número 567
que a sessão disse antes de fechar o inventário.

O inventário completo dos arquivos está em `reviewer-structure-2026-11-14-files.tsv`: cada caminho recebe um grupo
primário e seu papel. Os commits de código foram relacionados aos grupos pelos arquivos que tocam; um commit pode
participar de mais de um grupo, portanto **a coluna de commits não se soma**. O grupo primário serve para não contar
arquivo duas vezes; chamadas entre grupos foram o objeto da revisão.

| Grupo | Estrutura | Arquivos produto / testes / ferramentas | Commits que a tocam |
| --- | --- | --- | --- |
| G01 | CPU, memória do guest e kernel | 14 / 4 / 5 | 6 |
| G02 | Serviços de áudio | 4 / 2 / 24 | 7 |
| G03 | Vídeo nativo e AV1 | 5 / 3 / 5 | 6 |
| G04 | Frente, comandos e split | 18 / 3 / 17 | 17 |
| G05 | Queries, fences e relógio | 13 / 7 / 19 | 28 |
| G06 | Buffers, mapeamento e coerência | 17 / 4 / 11 | 37 |
| G07 | Texturas, aliases e ASTC | 26 / 4 / 12 | 44 |
| G08 | Captura e lowering nativo | 31 / 7 / 0 | 216 |
| G09 | IR, recursos e programas de índice | 26 / 1 / 0 | 39 |
| G10 | Pipelines, backends e capacidades Vulkan | 91 / 9 / 0 | 124 |
| G11 | Políticas, estatísticas e operação Windows | 26 / 8 / 17 | 117 |
| G12 | Ferramentas de verificação e corpus | 0 / 1 / 86 | 179 |

**Como foi lido:** diff acumulado por família, estado final dos donos/consumidores e passagens entre eles; em seguida,
relatos e oráculos que sustentam os contratos. Esta é revisão das estruturas resultantes e dos caminhos descritos
abaixo, **não leitura linha por linha dos 520 arquivos nem revalidação de cada opcode, teste, imagem ou log histórico**.
Os testes e ferramentas de apoio entram no inventário; seus pontos de entrada, isolamento e evidência foram conferidos,
sem alegar execução de todos. Desenhos e pareceres já coerentes foram usados como contexto, não como substituto da leitura
dos contratos. Suspeitas novas abriram somente as três sondas da seção 4.

## 2. Passagens estruturais conferidas

| Grupo | Caminho e invariante conferidos por leitura | Resultado / limite |
| --- | --- | --- |
| G01 | `WaitForAddress` → wrappers lp64/ilp32 → `KAddressArbiter` → leitura de faixa; `Low32` mantém os tipos antigos e o tipo 3 usa 64 bits/alinhamento 8. LSE compartilha o laço exclusivo, preserva flags e repete a instrução quando o store falha. `HandleRasterizerWrite` → dirty manager mantém W1/P0; o cache experimental de páginas foi retirado | sem [B] novo; a fonte ABI e os testes relatados de O1.3/O1.6 permanecem. Sem kernel real ou execução ARM nesta sessão |
| G02 | `audio.cpp` → lista por processo de serviço → sessões e timer. O filho retém o pai, o timer não retém o filho; remoção/eventos/sink sob o mesmo lock, unlock antes da destruição do pai e espera do timer. Aritmética do ring e conversão ficam no helper puro. `CircularBufferSinkInfo` não trata índices como ponteiro de upsampler | sem [B] novo; protocolo ainda tem as suposições declaradas de O1c. Sem sink real |
| G03 | serviço de vídeo → worker AV1 → decoder → frames com planos próprios → imagem/fence. Stop/Reset juntam o worker antes de liberar decoder e transfer memory; o backend FFmpeg retém metadata por pacote/frame e não troca um stream vivo de backend. Formato/stride são conferidos antes de copiar | sem [B] novo nesta faixa; **VIC-B1 a B8 preexistentes continuam fora deste aceite**, `video-plan.md` 7. Sem decoder/driver real |
| G04 | submissão → palavras capturadas → `DmaPusher` → anel → engine/sink → draw. A frente não consulta caches; o payload sujo é consultado na trás. C-2 perde a crença em caminhos não interpretados e preserva sink/shadow. `CmdDiag` tem resultado terminal sob lock, pin da alocação e quarentena GPU separados do timeout da CPU; a cópia nunca vira fonte de execução | sem [B] novo; o diagnóstico conserva as qualificações AMG/limite de dependências. Rebind da sombra da frente continua a hipótese de Walk-D13, não reparada aqui |
| G05 | report → cauda de segmentos → seal → sincronização → fence → Pop → publicação. `PrepareCounter` precede locks de buffers/texturas; flags de query são atômicas e a decisão de publicar compartilha o lock com a escrita. Slot só retorna após `cpu_done && gpu_done && published`; o banco espera também seu tick. Reset vira passo de zero, sem misturar épocas | sem [B] novo; o custo e os limites GPU de 7.5 permanecem. Receita do reducer e chamadores de espera lidos; sem Vulkan real |
| G06 | mapeamento → geração → chave do memo → resolução → sincronização/marca → download. P1 publica entrada/saída; chave inclui espaço/canal e fato variável; epoch invalida ids de buffers; modo de fence exato não pula sua espera. CQ4 mantém o conjunto de intervalos como autoridade. M17 separa holder/entrada, declara orçamento e mantém acesso dinâmico global | 7.9-B9 fechado no delta (`gpu-contract-inventory.md` 7.9.57). **7.9-B6** e a corrida herdada da page table continuam abertos; geração não é lock. Janelas de 8 MiB continuam mitigação |
| G07 | clear/alias → decisão de upload → registro/cópias → descarte → cópia publicada das faixas. P-2a só pula quando a cópia real cobre o alvo e não há decode assíncrono posterior. Staging é deferido até o último uso gravado. ASTC/BC usa reserva por upload e temporários aposentados por tick, com limite do cache livre e fallback de alocação | sem [B] novo; 7.10-D5, 7.11-D7, custo/pico de memória e a mitigação de descarte preservados. Não afirma precisão de toda leitura após descarte |
| G08 | captura → code compartilhado → scan da reserva → operandos declarados/shadow → dispatch de famílias → CFG Maxwell. Acessor recusa campo não declarado e spans na reserva; reescrita e decisão de shadow usam a declaração comum. Recusas tardias passam pelo epílogo; fallback de barreira é seleção explícita de política | sem [B] novo na estrutura de lowering; `warn`, reconvergência relaxada e formas sem corpus continuam limites de S15/S16. Não é prova universal da semântica de cada forma |
| G09 | IR → rastreio de endereços → tabelas/candidatos → orçamento → alcance escrito → descriptor → programas de índice e textura. R7 separa unidades mantendo estado por chamada; tabela comum de opcodes reduz divergência entre classificação e conversão. Constantes entram por ambiente, não por chave de jogo | sem [B] novo além dos pendentes preservados. Os bancos entram na identidade inteira após 7.9-B9; acesso global não garante que toda escrita foi marcada (7.9-B6) |
| G10 | ambiente destacado → tradutor/emissor → módulos/Info próprios → pipeline → bind/draw/dispatch; capacidades por estágio, recusa de backend sem task/mesh, limites de mesh e 128 bindings só em compute. Scheduler conserva o bit de compute entre command buffers e emite dependência fora do render pass. Temporários/descritores são aposentados pelos donos | **Cache-B1** novo, herdado e independente, `architecture-plan.md` 12.7: ainda há leitura do canal vivo no worker. Demais ligações sem [B] novo; S16-D4/D5 e gates Windows continuam |
| G11 | políticas congeladas → log efetivo → dono que as aplica; FrameStats/Health fecham após os produtores e mantêm estado da sessão; Windows combina perfis, preserva ambiente no finally e grava build/variáveis/CSV. `perf-report` distingue ausência de zero e a janela automática de trecho escolhido | **Stats-B1** novo em `BackStats`, não em `Health`/FrameStats: contadores de intervalo atravessam partidas (`back-thread-split-plan.md` 3.24). Perf-D8/Win-D1 permanecem |
| G12 | árvore compilada → objetos → caso/corpus → artefatos → referência → comparação; fronteiras entre teste do produto, réplica de runtime e compilação aproximada conferidas. `pipeline_cache.py` tem leitor com limites e recusa truncamento; `msvc-check` diz parcial/não conferido e continua aproximação | **R1-B2** (identidade da árvore dos objetos) e **S16-B2** (referência sobrescrita) novos. Não invalidam retroativamente um relato que usou pastas separadas; ver seção 4 |

O aceite por leitura conserva as obrigações de jogo/custo e o orçamento cumulativo. As interfaces e os donos se mantêm
reconhecíveis; os achados novos vieram das fronteiras **sessão/processo**, **árvore/objeto**, **referência/resultado** e
**ambiente destacado/canal vivo**. Não há pedido de reestruturação por tamanho ou de reescrita desses subsistemas.

## 3. Achados e deltas

| Item | Resultado atual | Fonte do parecer |
| --- | --- | --- |
| 7.9-B9 | fechado no delta; M17 `aprovado`, falta Windows/custo | `gpu-contract-inventory.md` 7.9.57 |
| S16-B1 | fechado; prova continua `bloqueado` pelo novo S16-B2 (tardio) | `native-shader-gaps.md` S16.50 |
| R1-B1 | fechado; R1 continua `bloqueado` pelo novo R1-B2 (tardio) | `architecture-plan.md` 12.6.16 |
| R5-B1 | fechado; R5 `aprovado`, falta Windows/custo | `architecture-plan.md` 12.6.16 |
| Stats-B1 (tardio) | novo: intervalo da partida anterior no relatório da próxima | `back-thread-split-plan.md` 3.24 |
| Cache-B1 | novo: crítico preexistente **fora da faixa**, independente, sem ocorrência medida; com planejador no backlog | `architecture-plan.md` 12.7 |

Os [B] antigos independentes (inclusive Logs-B1/B2, 7.9-B6, 7.5-B11 e VIC-B1 a B8) não foram fechados por esta revisão.
Os quatro deltas que chegaram foram lidos na árvore integrada; relatos/mutações coerentes foram conferidos, não repetidos.

## 4. Sondas novas, abertas pelas suspeitas

### 4.1 Referência da prova é substituída antes de comparar (S16-B2)

Suspeita: `proof.sh` faz `mv` para o argumento de saída antes do `cmp` com o argumento da base. O script não impede que
sejam o mesmo caminho. Reaproveitado o mecanismo `CXX` substituto de `proof_tests.sh`, sem rodar sua suíte: o produtor
controlado oferece modos A/B/C, todos completos, status 0, um programa. Geração com digest de zeros cria a base.

- Controle: digest de uns, **saída e base diferentes** → retorno **1**, `DIFFERENT`; base antiga intacta.
- Caso: mesmo digest novo, **saída = base** → retorno **0**, `EQUAL to the baseline`; a base antiga foi substituída pelos
  bytes novos e ficou igual à saída do controle.

Script real de `9fb206d`, compilador de controle somente nesta sonda, logs em `/tmp/vibeden-structural-proof-alias/`.
Não executou lowering nem repete a suspeita de produtor falho de S16-B1: aqui o produtor termina normalmente e completo.

### 4.2 Contadores de intervalo sobrevivem à sessão (Stats-B1)

Suspeita: `BackStats::BeginSession` só limpa os relógios e `DrawThread`; `Shared` é global. Reutilizados os tipos reais
`DrawThread`/`Shared`, `LogBudget` e `Health`; **corpo de BeginSession extraído sem alteração** do `.cpp`, em uma TU de
sonda, com os globais necessários definidos nela. GCC 14.2/C++20/O2, sem Catch2 ou runtime do emulador.

```text
antes: DrawThread.draws=123, Shared.fences_signaled=400, Shared.sample_reports=800
após BeginSession: draws=0 fences=400 sample_reports=800
próximo report, zero fences novas em 4 s: 400 exchange(0) / 4 = 100 fences/s
controle com contador limpo antes de BeginSession: 0 fences/s
```

O `Report` completo **não foi executado**: a divisão por segundos e o `Take(shared.fences_signaled)` são leitura de
`back_thread_stats.cpp`, `Report`; a persistência dos contadores e o controle foram executados. Fonte/binário em
`/tmp/vibeden-structural-backstats-probe.*`. Não é falha do novo `[Health]`, que a mesma chamada zera corretamente.

### 4.3 Outra árvore recebe o objeto da primeira (R1-B2)

Suspeita: o `objects.mk` muda o caminho das fontes, mas o alvo, o `.d` e a decisão de rebuild só dependem de mtime.
Procurado o mecanismo existente antes da sonda: `ir_suite.sh` já é o construtor incremental que o fingerprint usa;
`native-mesh-harness/run.sh` também gera Makefile. Reaproveitado o **script real byte a byte** em duas árvores mínimas
A/B em `/tmp`, com a disposição de pastas esperada, a mesma lista de fontes e headers externos vazios (nenhuma fonte
da fixture os inclui). Só `review_probe.cpp` tem código: `review_tree_value()` retorna 1 em A e 2 em B. Todas as fontes
das duas árvores têm mtime anterior à construção, como em duas worktrees abertas antes de executar os braços.

Executado `NATIVE_IR_BUILD_ONLY=1`, mesmo `NATIVE_IR_OUT` para A e B. Compilador/make reais; nenhum CXX substituto:

```text
A com saída compartilhada: objeto ligado retorna 1
B com a mesma saída: objeto ligado retorna 1; mtime do objeto não mudou
B com saída isolada (controle): objeto ligado retorna 2
```

As outras fontes esperadas pelo script são TUs vazias da fixture. O objeto é ligado com um main mínimo que imprime o
retorno; **não é build do tradutor nem execução do fingerprint/corpus**. É execução do mecanismo real que escolhe os
objetos deles. Sem paralelismo, crash ou erro de compilação: execução normal pode provar a árvore errada.
Arquivos/logs em `/tmp/vibeden-structural-build-root/`; nenhum código de produto foi alterado.

## 5. Limites e rastro

- Cache-B1 foi verificado por leitura dos dois lados e do caminho assíncrono; não houve TSan, troca real de canal nem
  driver sem geometry shader. A classificação distingue a corrida do código da hipótese de ocorrência em jogo.
- Não foram repetidos corpus, suites, mutações, sanitizers, SPIR-V, MSVC-check ou provas já relatadas. Não houve build
  completo, GPU, jogo, áudio/decoder reais, PowerShell ou A/B. Nenhuma métrica de ganho nova foi produzida.
- Não foram abertos subagentes, integrados branches de velocidade, enviados comentários externos nem avançado o `main`.
- Documentos e inventário são a entrega. Os casos dirigidos ficaram em `/tmp`; as condições dos reparos estão nos
  respectivos pareceres, para virar testes persistentes nas ferramentas/contratos existentes.
