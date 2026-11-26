# Registro do handoff do planejador

Texto movido de `handoff-planner.md` sem mudar (revisão de rotina de 2026-11-12, Rot-D4: o handoff passava do teto).

## Retirado (as linhas mais antigas da seção 7)

| Conclusão | Por que caiu |
| --- | --- |
| "O custo do 7.9 se resolve na contabilidade e no alcance escrito" | a E1 tirou a contabilidade do perfil e o FPS não mudou; o custo é o alcance, dos dois lados (7.9.14, 7.9.18) |

## Armadilhas (a seção 8 inteira em 2026-11-12)

- **Dump de shader que chega vai para o zip único** (usuário, 2026-11-12; `docs/dumps/README.md`):
  `python3 -I tools/dumps/shader_zip.py add <origem> <zip>` no commit em que é recebido ou usado; nada de zip ao lado.
  Ao encerrar um item de shader (implementado **e** validado no Windows), tirar os programas dele com `drop`, depois de
  conferir que o caso de teste do repositório cobre a forma. Hoje nenhum item de S13 a S15 está `encerrado`: nada saiu.
- **Guardar o log é parte de analisar a rodada** (usuário, 2026-11-12; `AGENTS.md` 2, "Histórico para voltar atrás";
  `docs/logs/README.md`): toda partida que a análise cita vai para `docs/logs/` no commit da análise, com a linha no
  `README.md` de lá, e o commit só sai depois de `python3 -I tools/logs-index/logs_index.py --check` sem `PROBLEM`.
  Não guardar duplicada, irrelevante nem defeituosa. Perfis de CPU e anexos (capturas, outras evidências) entram do
  mesmo jeito, na pasta da rodada; captura de tela **recortada na janela do jogo** antes de guardar. Caso que motivou: a partida do Bananza de `d89f3c5`, citada em
  S13.46 pelas 22 recusas, ficou fora do repositório até a limpeza de 2026-11-12.

- **Antes de concluir a causa de um custo, ache o caminho no código e a regra que recusa.** Em 2026-11-11 o planejador
  atribuiu os envios caros do Ocarina a um caso dos forks sem olhar o contador: o envio era de um alvo criado em clear,
  por outro motivo (`gpu-contract-inventory.md` 7.10.31). O mesmo dia mostrou o caminho certo: ler a mensagem de erro,
  abrir a linha que a gera e a que vem depois (a forma A era recusada por uma regra de tamanho, S13.39).
- **Opção do emulador muda o que o jogo faz.** `GPU Clocks` mudou a criação de imagens em 3,6 vezes (7.10.32); a
  configuração por jogo anulou uma opção global sem aviso (7.11.15). Confira as opções de cada partida no `.info` antes
  de comparar duas.
- **Travada que se repete a cada partida não é shader novo:** é pipeline recusado, que não entra no cache
  (`perf-ledger.md` 2, "P-3 refinado"). `Total Pipeline Count` igual entre partidas é o sinal.

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores; perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1`.
  O `status` (e o menu) avisa quando a cópia difere do script da árvore e quais perfis do exemplo faltam no config local.
- `vibeden.ps1 tests` usa `TestBuildDir` e `TestFilter` do config; um `vibeden.local.psd1` antigo cai nos padrões.
- A primeira partida de uma build nova compila shaders: compare a segunda. No Ocarina, sem o cache de pipelines em disco a
  abertura demora e a queda vem minutos depois.
- `semtitulo` no nome do CSV de quadros: o jogo foi carregado pelo `main`, sem NACP.
- Vários agentes em segundo plano ao mesmo tempo esgotam o limite de uso da conta e morrem sem commit: um de cada vez.
- Para o `msvc-check` instanciar os gabaritos do cache, passar as unidades do Vulkan com `--all-lines -- <arquivos>`.

<!-- moved from docs/handoff-planner.md on 2026-11-14: the whole handoff as it was before docs/plan.md took the order, the decisions and the retired conclusions -->

# Handoff do planejador até 2026-11-14 (texto como estava)

Atualizado: 2026-11-14, noite · `dev` no commit deste handoff · `main` = `dev` neste commit (marco de 2026-11-14)

## 1. Agora

- **Chão do Bananza (2026-11-14):** desenho da etapa 1 do consumidor de command lists escritas pela GPU **aprovado**
  (`gpu-produced-data-plan.md` 15.16; decisões do usuário em 15.12 e 15.15). Pedido ao codador em `inbox/coder.md`
  (15.17). Depois: leitura da entrega, diff ao revisor, rodada no Windows (Bananza `cut`/`off`, FE contra a âncora,
  Ocarina; primeiro número: entradas positivas por segundo no Bananza).
- **MARCO (2026-11-14, noite): `main` = `dev` neste commit, sem merge.** Entram: fase 2 de M17 e o slot não mapeado
  (7.9.62), os níveis das estatísticas (3.34, 3.37), a ordem de compute, R1 (12.13), S16 (S16.60) e o índice de logs
  (Logs.7). Saldo do FE −3,5% em FPS contra a âncora, dentro do teto (`perf-ledger.md` 2). **Fica aberto, sem segurar o
  marco:** 7.9-B6 (preexistente, só deduzido, `backlog.md`); a conferência do Ocarina `base medio` e a sombra que pisca
  (S16.56), na próxima rodada dele; 7.9-D28 adiada (7.9.63). **A `refactor-lowering` já está no `dev` e foi ao `main`** (R1 a R5 e R7,
  `architecture-plan.md` 12.6.11 e 12.6.15; conferido em 2026-11-14: dos 60 commits do `origin/tempo` que não são
  ancestrais do `dev`, 57 são as cópias de antes do rebase, com o mesmo assunto no `dev`; os 3 restantes são o braço de
  A/B "tempo only" e dois docs da `speed`). Os itens abaixo que dizem "nada disso está no `dev`" ou "na branch
  `refactor-lowering`" são anteriores e estão superados. **Próximo:** a refatoração de desempenho do Ocarina e a `speed`
  rebaseada por cima do `dev` (96 commits fora dele; ela se adapta, sem merge).
- **PRIMEIRO (2026-11-14, noite): o build `d1930fc` compila e o Ocarina chega à cena 3D** nos dois braços
  (`gpu-contract-inventory.md` 7.9.57 e 7.9.58; `docs/logs/2026-11-14-carga-d1930fc/`). A parada da primeira partida era
  a primeira construção dos quatro computes da fase 2 de M17 (~27 s cada, hipótese forte: compilação no driver, que
  depois guarda). O padrão continua `bind`. **Relato do usuário (S16.56 de `native-shader-gaps.md`):** no Ocarina a imagem
  está certa "aparentemente", fora o desempenho e **a sombra, que continua piscando** (a ordem de compute não a
  resolveu); no FE nada de estranho. A piscada e a conferência dos meshes ficam para depois, por decisão dele. **Entregue e no `dev`, sem parecer:** a correção das leituras de slot não
  mapeado (os 453 `assert false`; `gpu-contract-inventory.md` 7.9.59 a 7.9.61, `inbox/reviewer.md` item 31). **Aberto sem
  pedido:** o roteamento compacto para a primeira carga. **Saldo do FE medido em `547225b` com a âncora no mesmo dia:
  −3,5% em FPS (20,14 contra 20,87; uma partida por braço; `perf-ledger.md` 2); o build compila e os
  níveis funcionam no `base` (`back-thread-split-plan.md` 3.33). Para o marco falta só o revisor** (usuário,
  2026-11-14: "esquece o Zelda... só esperar o revisor voltar"): pareceres dos itens 28, 30 e 31 de `inbox/reviewer.md`.
  O Ocarina `base medio` vira conferência da próxima rodada dele. 7.9-B6 não segura o marco: é preexistente
  (`backlog.md`, crítico só deduzido). Com os pareceres sem [B], o `dev` vai ao `main` sem merge; com [B], volta como
  delta antes. **O tempo de construção de cada pipeline no log já existe na `speed` (V4 de
  `docs/speed-round.md` de lá): não pedir de novo.** No rebase da `speed` sobre o `dev`: grupo `shaders` nos níveis do
  relatório e o `perf_report.py`, que os dois lados mudam (7.9.58). **Entregue e no `dev`:** níveis e grupos do
  relatório de estatísticas (`back-thread-split-plan.md` 3.29 a 3.32; `3e19b3f..4be408d`); fechado e integrado sem parecer
  commitado, por ordem do usuário: parecer do desenho e do diff devidos (`inbox/reviewer.md` item 30). **O perfil `base`
  agora escreve só o básico**: os roteiros de `windows-pending.md` dizem o nível que cada linha pede. **Ordem do usuário
  (2026-11-14): deixar tudo funcionando no `dev` e levar ao `main`; a `speed` se adapta depois.**
- **2026-11-14, noite (planejador do `dev`): os bloqueantes dos pareceres do dia estão corrigidos e entregues.**
  Fechados pelo revisor: 7.9-B9, S16-B1, R1-B1, R5-B1, R1-B2 e Stats-B1 (este espera só o Windows, `windows-pending.md`).
  **Com o revisor, como delta (`inbox/reviewer.md` item 28):** o resto de S16-B2 (`native-shader-gaps.md` S16.54 e
  S16.55, `0057505`: os artefatos da prova numa pasta criada pela execução) e R1-B3 com R1-D1
  (`architecture-plan.md` 12.11 e 12.12, `fa788be` e `a4a468e`). **Cache-B1** fica no `backlog.md` (decisão em
  `architecture-plan.md` 12.8). Continuam abertos: Logs-B1/B2 sem delta; 7.9-B6. **Ponto de build do Windows: a ponta
  do `dev`; revisão da tradução 8, cache de shaders na versão 47.** **Regra do usuário (2026-11-14): o planejador do
  `dev` commita no `dev`; quem trabalha em outra branch fica nela até o trabalho todo estar pronto. O planejador pode
  abrir subagente codador desde que tenha tudo sob controle (worktree próprio, sem push, `dev` só anda depois da
  leitura).** Lição da sessão: um fechamento de [B] sobre "arquivo que a ferramenta destrói" deve isolar todos os
  artefatos, não proteger só o par citado na sonda (S16.51 voltou por isso).

- **PASSAGEM (usuário, 2026-11-14, manhã): o `dev` passa a ser cuidado pelo revisor e por outro planejador.** A sessão
  que escreveu o item abaixo **não empurra mais no `dev`**: segue na branch `refactor-lowering` (local à sessão dela,
  rebaseada sobre `84d19a3d`; cópia em `origin/tempo`, cujo primeiro pai é sempre a ponta da branch), com os blocos R1 a
  R5 e R7 e, daqui em diante, a rodada de velocidade. O estado dessa linha fica **na branch**, em
  `docs/handoff-branch.md`, para não disputar este arquivo. O que é do `dev` e fica com quem assumir: a rodada do
  Windows da primeira linha de `windows-pending.md` (ponto de build `980fc262` ou depois), a análise dela, os itens 12 a
  23 de `inbox/reviewer.md`, o portão do `main`, e a decisão de quando trazer a branch (ensaio de integração descrito
  mais abaixo; a branch só anda por cima do `dev`, sem merge).
- **ESTADO AO FIM DA NOITE DE 2026-11-14 (ler primeiro; os itens abaixo que o contradisserem são anteriores).**
  **Ponto de build: `dev` em `980fc262`** (ou qualquer commit depois, só docs). Nada depois de `7dc0cfc8` foi compilado
  pelo MSVC; a aproximação da nuvem sobre a faixa inteira dá 34 de 34 arquivos conferidos, 0 achados. O build traz:
  (1) fase 2 de M17 (até 128 storage buffers em compute; 7.9.52); (2) as três chaves de bissecção (S16.38); (3) **a
  ordem das escritas de compute no Vulkan, política `compute_write_order=barrier|legacy`, padrão `barrier`** (S16.43 a
  S16.46): é o candidato mais forte para a sombra que pisca, achado na busca do histórico da referência (`57ed438cdc`,
  geral) e conferido no nosso código. **Roteiro da rodada: primeira linha de `windows-pending.md`** (com a atribuição:
  se não piscar, `compute_write_order=legacy` e `native_table_pointers=direct` dizem qual resolveu; A/B de custo devido
  no Ocarina e no FE). **Se a piscada continuar com tudo ligado:** as chaves antigas e depois os candidatos 3, 2 e 6 da
  tabela de S16.43. **Na branch local, fora do `dev`, guardados em `origin/tempo`:** os blocos de refatoração R1 a R5 e
  R7 (item próprio abaixo); entram no `dev` depois de este build compilar e rodar. **Hipóteses descartadas na noite, com
  evidência:** a barreira de workgroup dos computes (S16.41) e entrada de tabela em memória escrita pela GPU (0/s na
  `212152`). **Fire Emblem:** os índices além do pool são dado de ponto flutuante lido como handle, não regressão
  (S16.42).
- **Reestruturação do tradutor de shaders nativos, na branch `refactor-lowering`** (coordenação e regras em
  `native-shader-gaps.md` S16.7; corridas A a F em S16.8 a S16.15; achados em S16.9). O `switch` acabou
  (`lower_to_maxwell.h` de 4.442 para ~230 linhas, 17 famílias em `frontend/ampere/lowering/`), com despacho por tabela, a
  conferência de forma (`Lowering::FormCheck`) e a política `native_form_bits` (padrão `warn`, S16.15.1). Prova:
  `tools/native-lowering-diff/proof.sh`, igual à base nos dois modos. **Nada disso está no `dev`.**
- **Integração no `dev`:** `git rebase dev` na branch, prova refeita no topo, `--ff-only`. Espera o usuário poder compilar
  (a branch só passou pelo `msvc-check`); os SHAs citados nos relatos mudam com o rebase e ganham linha nova no
  `validation-log.md`.
- **No `dev`, código do emulador desde o último build do usuário (`8a93fa6`), sem revisão:** `cc3ef430`, `8e52e87b`,
  `84c9e69c` (C-2), `0cd4d43c` e `a7d8fd81` (P-2a). Roteiros em `windows-pending.md`.
- **Parado, esperando o usuário:** luz estourada (teste da precisão da GPU em `High`, S15.76); sombra (captura do Nsight,
  S15.75); porta estourada. Dumps do FE, do Pokopia e do Bananza para o zip (S16.9 M11).
- Auditoria M3 (`native-shader-gaps.md` S16.16): contadores de H2(a) e H3 e recusa de compute sem subgrupos entregues
  (S16.17) e revistos a fundo (S16.18: os dois contadores medidos no zip pelo caso oculto com `EDEN_NATIVE_INFO_REPORT`;
  contador de propriedade da tradução mede-se no zip antes de pedir partida). M-1 espera A/B (muda a saída de todo programa com fp16 na NVIDIA). Próximo passo, sem
  depender do usuário: contadores de M-5 e M-6; declarar as famílias que faltam (S16.15); partir o
  `native_shader.cpp` (Smell-D12); depois `ConfigureImpl` (Smell-D10).
- **Fato do usuário (2026-11-13), não perguntar de novo:** no Fritchii o Ocarina "funciona perfeito" (sombra, porta,
  luz). Os três defeitos de imagem em aberto (`native-shader-gaps.md` S15.75 e S15.76) são diferenças nossas contra a
  referência, a achar por diferencial contra o código dela; a luz lá passa por um remendo por título
  (`oot_visual_workaround.h`), que aqui não pode ser portado como está (`AGENTS.md` 4). Regra de conduta: não pedir ao
  usuário confirmação do que a referência já responde, nem teste que ele já fez ou já disse que está em espera.
  Antes de qualquer pergunta sobre o que a referência mostra, olhar os anexos de `docs/logs/` (tabela de anexos em
  `docs/logs/INDEX.md`): há capturas do Fritchii na cabana e na porta (`2026-11-12-porta-0edacc7/`,
  `2026-11-13-fritchii-undef-zero/`, `2026-11-11-710-keep-e96dfaa/`) ao lado das nossas.
- **Referências (usuário, 2026-11-13):** Lichii é o generalista, Fritchii é focado no Ocarina (`AGENTS.md` 4). O oráculo
  de descritores e a paridade por commit (`architecture-plan.md` 12.5 A e B) usam o Lichii como fonte principal; há um
  clone raso do `xLichx` (`nx2`, `87d84d51`) em `/home/user/xlichx` nesta sessão (não registrado como raiz: as regras de
  agente de lá não valem aqui). M15, M16 e M17 existem nos dois forks.
- **Pedido do usuário (2026-11-13): aproveitar a branch alternativa e analisar o que mais refatorar "para uma
  arquitetura mais limpa e confiável", depois das etapas em curso** (porte de M15, verificador de vazamento, M17, a
  corrida de registradores declarados). Entrega: um levantamento que **estende** `docs/history/code-smells-2026-11-12.md`
  (não refaz), com lista ordenada: item, classe de defeito silencioso que ele tira, custo, a rede de prova de
  comportamento idêntico, e o que não vale mexer. Critérios novos, das causas raiz de hoje (`native-shader-gaps.md`
  S16.20.2): conhecimento escrito à mão em mais de um lugar que precisa concordar; padrão permissivo para o que não se
  conhece; verificador que herda a suposição do que verifica; lógica presa em arquivo que a nuvem não compila e que
  caberia em cabeçalho puro com harness. Candidatos já vistos: o passe de rastreio de storage e a ligação no cache de
  buffers (M17 vai mexer fundo); um canal único para degradação do backend SPIR-V (S16.16); `ConfigureImpl`
  (Smell-D10); `texture_cache.h` e `buffer_cache.h` por contrato; `BackStats::Report` (Smell-D11); o arquivo de testes
  (Smell-D12); `getenv` fora da L4 (Smell-D13). Blocos independentes, para um não prender os outros no build do usuário.
- **Ordem do usuário (2026-11-13): "vá fazendo tudo aí até o próximo marco; acredito que tenha tudo pra testar; não
  precisa de Bananza e Pokopia."** Sem perguntas e sem pedir dump novo. **Marco definido pelo planejador ("`dev`
  unificado, classe da porta fechada, luz e sombra atacadas"), nesta ordem, um codador por vez, cada um no worktree
  próprio, `dev` só avança por `--ff-only` depois da leitura:**
  1. integrar a branch rebaseada (reestruturação + M15 + M17 fase 1 numa linha só);
  2. registradores declarados com ponto único de leitura e o verificador de vazamento que decodifica a saída
     (`native-shader-gaps.md` S16.20.2, guardas 1 e 2; fecha M15 e M18 por construção);
  3. M16, a dobra de `IMul32` por 0/1 e a recomposição das metades (ambiente do céu), com a medida no zip;
  4. sombra: a diferença de descritor em `CB0+0x520` nos 76 fragmentos (tabela de 1.025 aqui, uma textura com `shl 4`
     na referência; S16.25), investigar na nuvem com o `native-ir-diff` e os caches de pipelines, e corrigir ou pôr
     atrás de política;
  5. o perfil dos testes tirado do `vulkaninfo` do usuário e o leitor do cache de pipelines.
  **Fim do marco:** um commit do `dev` para o usuário compilar, com a lista do que olhar em `windows-pending.md`. Depois
  dele: M17 fase 2, os contadores de ligação e o relatório de saúde (`architecture-plan.md` 12.5 D a F), a análise
  ampla de refatoração.
- **Segunda placa do usuário: RX 9070 XT (AMD), log de 2026-11-13.** O FE não desenha nela: o HMMA por software
  recusa subgrupo que não seja garantido em 32 lanes (`hmma-design.md`, nota de 2026-11-13). Usuário: "não é pra arrumar
  agora, apenas considerar no desenho". Vale como requisito de desenho para tudo que conta lanes.
- **Marco, item 1 feito (2026-11-13): a branch entrou no `dev` por `--ff-only` (`49390092`; `native-shader-gaps.md`
  S16.26 e S16.27).** Uma linha só. O worktree `/home/user/Vibeden-refactor` (branch `refactor-lowering`) é o do codador:
  antes de cada entrega, `git -C /home/user/Vibeden-refactor merge --ff-only dev`. **Item 2 feito e integrado (corrida G,
  `native-shader-gaps.md` S16.28 e S16.29; cache de shaders 42).** **Item 3 feito e integrado (M16, S16.30 e S16.31; cache 43): o
  programa de ambiente do céu está no zip (`b8f58972561fa477`) e roda na sessão do usuário.** Também entrou, por outra
  sessão, a etapa 1 do HMMA na AMD (`hmma-design.md`). **Item 4, investigação feita (S16.32): a tabela de
  sombra das luzes e a oclusão não são a diferença contra a referência; nenhum código justificado.** Sobram: M17 fase 2
  para a folhagem (desenho a escrever) e a captura de quadro para a sombra do sol. **Item 5 feito e integrado
  (`native-shader-gaps.md` S16.33): `EDEN_NATIVE_HOST_FACTS` dá ao caso oculto o host e o perfil reais das duas placas
  (`docs/reference/host-*/host-facts.txt`, `tools/host-profile`), e `tools/dumps/pipeline_cache.py` lê o `vulkan.bin`.**
  **MARCO FECHADO NA NUVEM (2026-11-13): o `dev` está pronto para o build do usuário; o roteiro é a primeira linha de
  `windows-pending.md`.** Nada depois de `daa290cd` foi compilado pelo MSVC.
- **Decisão (planejador, 2026-11-13): rodada na nuvem sobre o zip que decide algo usa
  `EDEN_NATIVE_HOST_FACTS=docs/reference/host-rtx5060ti-610.88/host-facts.txt`.** O host escrito à mão estava errado em
  cinco campos (S16.33, tabela A.5); o que pesa: `support_float16` (a placa do usuário fica sem float16 pelo próprio
  `vulkan_device.cpp`, e 320 programas traduzem diferente) e o perfil de compute (`prefer_subgroup_ballot_reduction`, 46
  módulos). Os números de S16.21 a S16.31 foram tirados com o host à mão; com os fatos da RTX o zip dá os mesmos 1.686
  emitidos, as mesmas 14 falhas e o mesmo módulo inválido, então nenhuma conclusão cai, mas contagens de instrução e
  módulos não são comparáveis entre os dois hosts. O padrão sem a variável não mudou (deixa para o revisor: trocar o
  padrão). Os caches de pipelines não trazem programa que o zip não tenha; trazem a chave e as variantes de ambiente
  (183 programas do Ocarina e 174 do FE leem outras palavras de cbuf em outro pipeline).
- **PORTÃO DO `main` (usuário, 2026-11-14): "se não houver regressão no Fire Emblem, jogamos pra main", e logo depois:
  "depois de terminar todas essas fases de refatoração e melhorias, claro."** O `main` **não** avança quando a próxima
  partida do FE chegar; avança no fim desta linha de trabalho, com o FE como última conferência. Lista do que fecha a
  linha (leitura do planejador; o usuário corrige se faltar ou sobrar):
  1. fase 2 de M17: etapa A (na branch), etapa B (cache de buffers, com a contagem de dispatches por programa e o memo de
     compute), integração e rodada;
  2. a sombra que pisca: causa achada e corrigida, ou mitigada com política (candidato integrado em `980fc262`:
     `compute_write_order`, S16.44; falta a rodada);
  3. modo selecionável para P-2a e C-2 e a regra da view nula da tabela de sombras (lote de chaves);
  4. refatoração: a análise ampla (critérios mais acima nesta seção) e os blocos escolhidos dela, **R1 a R5 e R7**
     (prontos na branch local, ensaio de integração feito; os mecanismos D a F de `architecture-plan.md` 12.5 são o R4 e
     o R5); R6 e R8 a R12 ficam para depois do `main`, com o motivo em 12.6.10 da branch;
  5. **conferência final: FE sem regressão** (critério na linha do FE em `windows-pending.md`), e então `git fetch
     origin`, conferir que o `main` é ancestral do `dev` e `git push origin dev:main` (sem merge; `AGENTS.md` 3).
  Vai por decisão do usuário: o que não tiver passado pelo papel revisor até lá fica dito no relato, com os itens de
  `inbox/reviewer.md` abertos. **A rodada de otimização (R1) fica para depois do `main`** (leitura do planejador:
  "melhorias" são as de imagem e confiabilidade em curso; o `main` serve de ponto estável antes de mexer em caminho
  quente). O planejador tinha proposto começá-la pelos drenos de `macro memory` e pela recriação do alvo de resolução
  dinâmica, e o usuário concordou ("exatamente"). **Correção do planejador (2026-11-14, relendo `perf-ledger.md` seção 2,
  "Parado na saída da cabana", item 2):** a conta medida diz que tirar **todos** os drenos rende no máximo ~2,5 ms por
  quadro, porque o resto da espera da frente é o tempo de trabalho da trás; o que se remove de verdade é a espera de
  fence (C-1, 5,6 ms, dos quais ~28% são o caso seguro pelo D5 de `ocarina-walk-design.md` 37) e o custo por draw da
  trás. A rodada segue a ordem do mapa (`perf-ledger.md` M.2), não os drenos; dizer isso ao usuário no relato.
  Uma partida do FE antes do fim continua útil como aviso cedo (a reestruturação muda a tradução de todo nativo), sem
  decidir nada.
- **Outra sessão mexeu no `vibeden.ps1` em 2026-11-14 (`afc60507..e80b389d`):** perfil composto e variável digitada no
  `run`. Empurra direto no `dev`: sempre `git fetch origin dev` e conferir antes de cada push.
- **R1 a R4 entregues na branch local e guardados no `tempo` (2026-11-14).** Worktree `/home/user/Vibeden-refactor`,
  branch `refactor-lowering`, sobre `51133b6a`: R1 `a4a82e49` e `6cf77d5f` (revisão única de tradução, impressão digital
  do zip), R2 `6e0820c3` (tabela dos opcodes globais), R3 `c3c77c7f` (mapa dispositivo → perfil em cabeçalho puro),
  relatos `bcb6863c`; R4, canal único de degradação: `440e7035`, `bb8a6c7a`, `bfe98c22`, `39afbb30`, `4d2b2304`, e o
  complemento do frontend Maxwell `a301ba63`, `224b1b64`, `8c037463`, `9ade269c`; `74f569f6` é a leitura do planejador
  e os desenhos fechados de R5, R7 e R10. **Os relatos 12.6.1 a 12.6.5, a leitura 12.6.5a e os desenhos 12.6.6 e 12.6.7
  só existem na branch.** Prova de cada bloco: a coluna de módulos da impressão digital do zip idêntica à de antes
  (conferida pelo planejador em `4d2b2304` e em `9ade269c`, com `fingerprint.sh check` OK nas duas pontas), 181 de 181
  campos de perfil e host iguais nas duas placas. Medida do R4 no zip: 43 + 9 entradas; as de imagem que disparam são
  `undeclared_dynamic_pointer_leaf` (5 programas do Ocarina, 3 do FE) e a barreira de workgroup (48 computes), que
  S16.41 mostrou igual à da referência e que desce para informativa no R5. **R5 entregue e conferido (2026-11-14):** `fde6ee85`, `f161b9f8`,
  `e47351f5`, `cae94d84`, `f1df98a5`, `c52238e9`, `9bccc548`, `91818e88`, relato `244a7992` (12.6.8): 24 sinais de saúde
  em ramos que já falhavam (storage, texturas, recusas), os totais da tradução por partida e o bloco `[Health]` impresso
  ao fechar o jogo pelo menu; `perf-report` lê o bloco. Conferência do planejador: lidos os trechos que a nuvem não
  compila (`buffer_cache.h`, `texture_cache.h`, `vk_rasterizer.cpp`, `core.cpp`, `back_thread_stats.cpp`,
  `shader_cache.cpp`), o classificador de entrada de textura contra `IsValidEntry`, e `msvc-check` sobre `74f569f6`
  rodado por ele: 13 arquivos, 12 conferidos, `core.cpp` não conferido (falta `tz/tz.h`; lá são duas linhas), 0
  achados. Contagens de casos e mutações: do relato. **Só o build do usuário compila esses sítios.** O que a rodada
  precisa mostrar está em 12.6.6 (a barreira aparece em `informational`, não em `image`). Texto sugerido para a célula
  do `storage-cache-harness` em `AGENTS.md` 6: no relato 12.6.8. **R7 entregue e conferido (2026-11-14):** `dcac0847` (o passe de storage em
  quatro unidades em `ir_opt/global_memory/`, só movimento), `b359ce8d` (primeiro caso direto do provador de alcance),
  relato `4c155bd7` (12.6.9); `fingerprint.sh check` OK sem regravar, rodado pelo planejador. `4b2f6a88` é a leitura do
  planejador sobre R5 e R7 (12.6.10). **Ensaio da integração feito (2026-11-14):** a branch rebaseada sobre o `dev`
  `1a8eb243` num branch de ensaio, 27 commits sem conflito, `msvc-check` sobre a faixa inteira com **62 de 62 arquivos
  conferidos e 0 achados**, `code_index --check` 0 problemas, impressão digital OK; o ensaio foi apagado. **Cópia de
  segurança:** `origin/tempo` em `d6fdafc3`, um commit de merge cujo primeiro pai é a ponta da branch (`4b2f6a88`); cada
  atualização é um merge novo sobre o `tempo` anterior, por push sem `--force`. Para recuperar: `git fetch origin tempo`
  e `git branch refactor-lowering <ponta do tempo>^1`. Os merges **não** vão ao `dev`. O `origin/refactor-lowering`
  continua com o histórico antigo (sobrescrevê-lo foi recusado pelo sistema de permissões; não contornar). **Nenhum bloco
  em implementação.** **O que fecha a refatoração no portão do `main` (decisão do planejador, 12.6.10 da branch; dizer
  ao usuário):** R1 a R5 e R7. R6 (caminho de todo draw), R10 (vinte scripts leem o arquivo de testes) e R8, R9, R11,
  R12 ficam para depois do `main`, cada um com o motivo lá. **Ao
  integrar no `dev`** (depois do build da fase 2 no Windows): rebasear no worktree (`docs/history/validation-log.md`
  já tem `merge=union` em `.git/info/attributes`). **Ensaio refeito sobre o `dev` `3250deb8`, já com a ordem das
  escritas de compute:** 28 commits, um conflito só, em `docs/handoff-coder.md` no commit dos relatos de R1 a R3 (ficar
  com as linhas dos dois lados: as de S16.44/S16.45 do `dev` e as dos blocos); o código aplica limpo (R5 e o porte tocam
  `vk_rasterizer.cpp` e `back_thread_stats.cpp` em lugares diferentes); na árvore do ensaio, `msvc-check` 62 de 62
  conferidos e 0 achados, `code_index --check` 0 problemas, `policy-harness/run.sh` verde, impressão digital OK. Depois
  do rebase: registrar a correspondência de SHAs, acrescentar
  em `AGENTS.md` 6 a linha do `fingerprint.sh check` e em 11 a regra de subir `TRANSLATION_REVISION` (texto sugerido em
  12.6.1 da branch), pôr os blocos em `inbox/reviewer.md` e rodar o `msvc-check` sobre a faixa inteira.
- **Refatoração, levantamento amplo feito e ordenado (2026-11-14; `architecture-plan.md` 12.6):** doze blocos
  independentes (R1 a R12). **Em implementação na branch `refactor-lowering`, fora do `dev`:** R1 (revisão única de
  tradução e impressão digital do zip), R2 (tabela única dos opcodes globais), R3 (mapa dispositivo → perfil em
  cabeçalho puro); depois R4 (canal de degradação) e R5 (saúde no emulador). Entram no `dev` só depois de o build da
  fase 2 compilar e rodar no Windows.
- **Ferramenta de saúde e cauda no `perf-report` (2026-11-14, integrado; `native-shader-gaps.md` S16.40, `AGENTS.md`
  7):** o `--summary` (que o `vibeden.ps1` grava no `.info`) passa a trazer as linhas `health` e a cauda do trecho
  jogado. Usar na análise de toda rodada em vez de grep à mão. A âncora do FE relida não tem os contadores novos (não dá para datar os 30 mil bindings nulos
  `unmapped` e os milhões de índices além do pool da `203814`; S16.40): ficam como item aberto de imagem do FE.
  Lowering conferido no corpus novo: zero vazamento em 3.146 nativos (S16.39).
- **FASE 2 DE M17 E CHAVES INTEGRADAS NO `dev` (2026-11-14; `gpu-contract-inventory.md` 7.9.52).** O `dev` é o ponto de
  build; roteiro na primeira linha de `windows-pending.md`. Primeira compilação MSVC do cache de buffers com 128 em
  compute. Cache de shaders 46. Depois disso, na branch `refactor-lowering` (que volta a ser igual ao `dev` e recebe o
  que vier): verificação do lowering sobre os 1.448 nativos aceitos (subagente de leitura) e os próximos planos.
- **ORDEM DO USUÁRIO PARA A NOITE (2026-11-14): "pode ir continuando sem minha permissão; depois dessa fase estar ok,
  pode enviar pra dev; depois continuar ou adiantar algum plano nessa branch, a seu critério"; "pode ir além depois de
  integrar na dev e terminar C-2"; "quando acordar quero boas novidades".** Estado: etapa A da fase 2 entregue e lida
  (branch `refactor-lowering`, rebaseada sobre o `dev`; os cinco computes com 66 a 106 descritores, zero não rastreado
  a 128; 7.9.47 a 7.9.49 da branch). **Em curso, um codador:** etapa B (desenho 7.9.50 da branch: 128 em compute, só
  Vulkan, máscaras num cabeçalho puro, medida de dispatches) e depois o lote de chaves (S16.37 da branch:
  `alias_copy_upload`, `front_instance_loop`, `buffer_table_depth_compare`). **Depois dele, nesta ordem:** leitura do
  planejador; subagente de verificação sobre o corpus novo (1.448 nativos aceitos; zip inteiro); integração no `dev`
  por `--ff-only` com o roteiro do build em `windows-pending.md`; e então adiantar na branch (análise ampla de
  refatoração; canal de degradação e relatório de saúde de `architecture-plan.md` 12.5), podendo implementar. O `main`
  não se toca (portão acima).
- **Fase 2 de M17, etapa A: o codador parou no aceite e o planejador ajustou o desenho (2026-11-14).** Na branch
  `refactor-lowering` (`89dabad2`, `426ff4e8`, `a90ba798`, relato em 7.9.47 **só na branch**): as regras de 7.9.46 dão
  142 a 164 descritores nos cinco programas, não 82 a 106. Causa: a regra que eu acrescentei ("a base pode ser phi de
  imediatos") cria arrays de campos escalares e de merges de registrador (bases 8, 2048, 4096). **Decisão: só base
  imediata cria array; folha de base em phi só vale se cair num array já declarado por base imediata no mesmo programa, e
  não cria descritor; a que não cair é contada como folha não declarada.** Esperado: 66 a 106 descritores, cabe em 128.
  O codador retomou com essa regra e a transcreve em 7.9.48 da branch (o arquivo é disputado; o planejador confere o
  texto ao ler). Dados dele para a etapa B: ~8 KB de SPIR-V por base de roteamento (módulos de ~1 MB), 102 a 118 palavras
  de cbuf distintas mais 10 a 46 entradas de tabela por dispatch. Achado lateral: 3 programas do FE com ponteiro
  carregado cujo holder não é de cbuf.
- **Chegada de 2026-11-14 (`native-shader-gaps.md` S16.36):** logs dos braços e do FE, Bananza, Pokopia e Mario
  Tennis no código unificado, e o dump com 1.448 nativos aceitos do Ocarina (zip em 8.524 arquivos, 32,4 MiB). FE sem
  regressão demonstrada (aviso cedo, não é a conferência do `main`). **Fila depois do codador:** um subagente de leitura
  roda os verificadores do lowering e o caso oculto sobre o corpus novo. O Bananza tem 7 programas com acesso global não
  rastreado e nenhum dump: se o usuário mandar um dump dele, entra na medida da fase 2 (não pedir de novo: ele dispensou
  Bananza e Pokopia em 2026-11-13).
- **Sombra que pisca, depois das três partidas sem recompilar (2026-11-14; `native-shader-gaps.md` S16.35):** `win0` e
  `keep` não tiram o defeito (janelas e descarte eliminados); com `tpoff` volta o "tudo claro" (a fase 1 de M17 é o que
  corrigiu a claridade, e a piscada só existe com ela). Pelas capturas é a luz direta do sol ligando e desligando na cena
  inteira. **Hipótese mais forte: os cinco computes da fase 2**, que escrevem por atômicos em arrays de ponteiros que não
  ligamos. **Ordem agora, um codador por vez:** etapa A (em curso na branch) → etapa B (128 bindings de compute, memo de
  compute, contagem de dispatches por programa; a rodada da fase 1 que ela esperava está feita) → lote de chaves (P-2a,
  C-2, view nula na tabela de sombras) → integração no `dev` → build do usuário. Não pedir mais teste ao usuário antes
  desse build.
- **Rodada do marco, primeira partida (2026-11-14; `native-shader-gaps.md` S16.34):** o `dev` `1b3b73bd` compila no
  MSVC e roda o Ocarina; M17 fase 1 e M16 agem no log; velocidade igual à da partida anterior (ruim: 28 FPS, cauda
  longe da meta). **Defeito novo relatado: sombra escura que pisca em alguns objetos com a câmera em movimento.** Três
  candidatos (janelas de 7.9.22 nos dados que M17/M16 passaram a ligar; `contained_images=discard` e P-2a na recriação
  do alvo de resolução dinâmica; a tabela de sombras das luzes resolvendo para profundidade errada), nenhum demonstrado.
  **Próxima rodada, sem recompilar: perfis `win0`, `keep`, `tpoff`** (`windows-pending.md`, primeira linha). Não
  perguntar de novo o que o usuário já disse; se nenhuma tirar o defeito, o próximo build leva políticas para P-2a,
  C-2 e a regra da view nula da referência (hoje sem modo selecionável). **Para a etapa B da fase 2:** 80 a 110
  dispatches nativos por quadro: contar dispatches por programa e fazer o memo de compute antes.
- **M17 fase 2 (2026-11-14):** medida feita (`gpu-contract-inventory.md` 7.9.45: são cinco computes, a declaração
  estrutural dá 82 a 106 descritores, a referência com 64 corta tabelas e não traduz um deles) e desenho fechado com
  pré-revisão (7.9.46): 128 bindings só em compute, sem poda por mapeamento, descartes contados. É a candidata mais forte
  para folhagem, névoa e sombra do sol (hipótese, do histórico da referência). **Etapa A (tradutor) em implementação na
  branch `refactor-lowering`, que NÃO entra no `dev` antes da rodada do marco:** o ponto de build continua sendo a ponta
  do `dev`. Etapa B (cache de buffers) depois da rodada; as duas entram juntas. Mudou de "código só depois da rodada"
  para isto porque a etapa A é toda verificável na nuvem e não toca o que o usuário vai compilar.
- **Folhagem no `dev` de `daa290cd` (usuário, 2026-11-13, relato): "ainda faltam algumas gramas e heras".** A fase 1 de
  M17 trouxe parte; o que falta tem dois suspeitos já anotados: a fase 2 (os 4 computes de culling com array de
  ponteiros, que na referência escondiam árvores e folhas) e a renderização condicional (no log `165754`, 37% dos draws
  terminam em `condition false`; a referência tem correções para contagem de oclusão lida baixa, `f26ad432ae` e a
  diferença do `xFritchx` em `vk_query_cache.cpp`). Conferir os dois no item 4 do marco.
- **O `dev` em `daa290cd` compila no MSVC e a porta da cabana está certa (usuário, 2026-11-13, captura sem log;
  `docs/logs/2026-11-13-dev-daa290cd`).** Primeira compilação real de C-2, P-2a, CQ2, CQ4/CQ5, dos contadores de M3, de
  M15 e de M17 fase 1. O interior ficou escuro e contrastado como na referência; **não se sabe qual das duas correções
  mudou a luz** (o braço `EDEN_POLICY=native_table_pointers=off`, sem recompilar, separa). Falta: partida com log dentro
  e fora da cabana (folhas, névoa, contadores, custo). A linha desta rodada no `validation-log.md` e a seção de análise
  entram no commit de integração da branch, para não conflitar com o rebase em curso.
- **A branch `refactor-lowering` compila no MSVC e roda (usuário, 2026-11-13).** Captura do Ocarina na cabana com o
  título `1c0ce82281-HEAD | MSVC 19.51.36260.0`, 29 FPS na barra, imagem igual à do `dev` de antes das correções (a
  porta continua branca: a branch não tem M15 nem M17, que estão só no `dev`). É a primeira compilação real da
  reestruturação. **Em curso: rebase da branch sobre o `dev` (codador, no worktree `/home/user/Vibeden-refactor`), para
  um build só ter tudo;** o `dev` avança até ela (`--ff-only`) depois da leitura do planejador. Enquanto isso, **nenhum
  commit novo no `dev`**, para o avanço continuar direto.
- **Também chegaram em 2026-11-13:** o `vulkan.bin` antigo do Ocarina (versão 39, `docs/dumps/pipeline-cache/`) e o
  perfil do `vulkaninfo` da máquina do usuário (`docs/reference/host-rtx5060ti-610.88/`). A fazer: o leitor do cache de
  pipelines e trocar os valores supostos de `UserProfile()`/`UserHost()` do caso oculto pelos do perfil.
- **Chegada de 2026-11-13 (`native-shader-gaps.md` S16.24):** o FE entrou no zip (662 `.ash`, 112 `brx`) e veio o
  cache de pipelines dele (`docs/dumps/pipeline-cache/`; **falta escrever o leitor**). Quatro programas de mesh do dump
  mostram o defeito de M15 vivo na sessão do usuário. Zip extraído desta chegada na sessão:
  `/tmp/claude-0/-home-user/0bdbe5e0-344c-54ad-8cfc-fd4e0fda732e/scratchpad/up-dump`.
- **M17 medido (`native-shader-gaps.md` S16.23):** em 44 programas do Ocarina a referência liga mais buffers de storage
  que nós (tabela de ponteiros e array de ponteiros); 42 são os nossos programas com acesso não rastreado. Em curso: o
  fase 1 implementada (`gpu-contract-inventory.md` 7.9.42 e 7.9.43, `a31d5ec1..b7ef48d6`), aguardando Windows; fase 2
  (array de ponteiros, 64 buffers por estágio) depois da rodada.
- **Processo (2026-11-13): três vezes hoje um push de documentos do planejador levou ao `origin/dev` commits do codador
  ainda não lidos**, porque os dois usam o mesmo branch local. A partir da próxima entrega: o codador trabalha num
  worktree próprio em branch próprio (`git worktree add ../Vibeden-coder -b coder/<item> dev`), e o `dev` só avança
  até lá (`--ff-only`) depois da leitura do planejador. `tools/native-ir-diff` já compara descritores: é o oráculo
  de `architecture-plan.md` 12.5 B, só falta imprimir o `indirect_offset` e rodar contra o Lichii.
- **Sem folhas nem grama (usuário, 2026-11-13: "só um chão verde onde deveria ter folhagem").** É o sintoma que a
  referência descreve em `8262db06fc` (o culling na GPU sem o buffer das transformações esconde árvores, folhas, névoa e
  luz do sol): **M17 sobe para logo depois do porte de M15**, à frente de M16. Causa raiz de M15 e as três guardas da
  classe: `native-shader-gaps.md` S16.20.2.
- **Claridade e cor lá fora, duas diferenças verificadas contra a referência (M16 e M17, `native-shader-gaps.md`
  S16.20.1):** a dobra de `IMul32` por 0/1 (ambiente do céu zero na referência antes de `691c3a066f`) e o storage atrás
  de ponteiro carregado (`8262db06fc`). Fila depois de M15: porte de M16 com medida; classificação e desenho de M17.
- **Suspeito da porta achado (M15, `native-shader-gaps.md` S16.20):** o dado do `ISBEWR` fora da proteção de
  registradores; a referência corrigiu em `b328477840` ("Ocarina door NaN"); 10 programas de mesh do zip caem nisso.
  **Portado em `03324236` (S16.21), aguardando Windows** (`windows-pending.md`). Paridade de sombra contra a referência: zero vazamento na
  ponta (S16.22, `tools/native-lowering-diff/shadow_parity.sh`, ~13 s; conferido pelo planejador com uma rodada). Método que achou: `git log --grep` no histórico completo da
  referência pelo sintoma, antes de qualquer hipótese própria.
- **Porta da cabana (usuário, 2026-11-13): "brilhante parecendo lava"; é defeito do desenho da porta, não só de
  exposição.** Ela é objeto de mesh e só passou a ser desenhada depois de `3782668` (`native-shader-gaps.md` S15.73 e
  S15.74): a silhueta sai certa, a cor sai estourada. Onde procurar, na nuvem: os programas de fragmento que sombreiam os
  draws de mesh e a interface mesh → fragmento (atributos por vértice e por primitiva), contra o tradutor da referência
  compilado na nuvem (S15.71, teste 2: o IR dos 13 programas de task e mesh bateu; o lado do fragmento nunca foi
  comparado). Depende da cobertura de fragmento do caso oculto (S16.19, em curso).
- **Fritchii fora do ar desde 2026-11-13** (o `Frizti/Lichii` também): a referência é lida de
  `docs/reference/fritchii-v5.8.4-4f5c531/` e das cópias do usuário, `xDarkWindx/xFritchx` e `xDarkWindx/xLichx`
  (`docs/reference/README.md`). Pista a ler, não portada: a query de samples que carrega a contagem em vez de zerar
  (diferença do `xFritchx` contra a tag; interessa a 7.5).
- No revisor: `docs/inbox/reviewer.md` 12 a 15, mais a branch inteira quando for integrada.
- Bloqueio: nenhum para o trabalho na nuvem.

## 2. Leia antes de agir

- `perf-ledger.md`, "Mapa de desempenho": a ordem única do trabalho de desempenho (A a H) e onde o tempo vai hoje.

- `architecture-plan.md` 5.0: a ordem vigente, com o estado de cada passo.
- `ocarina-plan.md`, "Estado por assunto": o que se sabe da queda e o próximo passo.
- `video-plan.md` 2 e 3: quadro e plano do vídeo.
- `gpu-contract-inventory.md` 7.0: estado dos achados 7.1 a 7.9.
- `native-shader-gaps.md`, quadro: S10 a S14, vivos (S14: recusas do dump de 2026-11-12, só leitura).

## 3. Aguardando validação

**Mudou de lugar em 2026-11-12 (revisão de rotina, Rot-D4: o handoff passava do teto):** o lote do Windows, lugar único
das pendências de Windows, está em `docs/windows-pending.md`. Quem cita "`handoff-planner.md` 3" chega lá por aqui.

## 4. Passagens em aberto

- Para o usuário: **nada até a decisão da seção 1** (sombras e ≥40 FPS na cabana). O que estava pedido e não
  rodou (C-00, C-0, FE tranquilo, EDS3 contra EDS2, o saldo do FE contra a âncora) entra nessa rodada só se ainda
  servir para decidir algo; C-R foi feito (`perf-ledger.md` 2, "Noite de 2026-11-12").
- Para o codador: `docs/inbox/coder.md` (B4 passos 5 a 8 por S15.48; os dois computes).
- Para o revisor: `docs/inbox/reviewer.md` (a revisão de lote do `logs_index.py`, que entrou sem revisão). Já voltaram:
  Perf-B1 fechado (`perf-ledger.md` 3 item 9), B5, delta do B4 e passos 1 a 3 do B4 aprovados (S15.39 a S15.41); P-1, D3 e D1 aprovados (`ocarina-walk-design.md` 15 e 19); D2 aprovado depois de Walk-B4 e Walk-B5 (pareceres 18, 24 e 28); S13d-B1 fechado (S13.42); 7.11-B4 fechado (7.11.17).
- Já voltaram: Tools-B1/B2 fechados e conversor aprovado (Tools.3); 7.11-B1 a B3 fechados e desenho aprovado (7.11.10); O5 aprovado (O0.19.4), delta do 7.5 aprovado (7.5.25), janelas do 7.9 aprovadas, 7.9-B4 fechado (7.9.29); rascunho do alcance provado bloqueado só por 7.9-B5 (7.9.24), fechado em 7.9.26; lote mecânico M1 a M4 e M7 aprovado (Lote.1), M1-D1 resolvida (bytecode retirado).

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |
| **Mitigação (4.1), só na branch `refactor-lowering`:** `native_form_bits=warn` como padrão (instrução nativa com bit ou campo que a forma não modela é baixada como antes, com aviso) | os quatro jogos de referência sem nenhum aviso, com FE, Pokopia e Bananza no zip: o padrão vira `refuse` | `native-shader-gaps.md` S16.15.1 |
| **Relógio de GPU em nanossegundos para canal nativo é o padrão (`native_gpu_time=nanoseconds`), confirmado pelo usuário em 2026-11-12** ("pode deixar o padrão correto (novo)"). É a unidade que o título nativo espera (referência: zortos `2940d9fab`, `01ee235c1`); o legado continua selecionável. No Ocarina o ganho não foi demonstrado (7.10.33); o FE desenha menos e roda mais rápido com ele | um jogo de referência quebrar ou perder imagem com o padrão e não com `legacy-ticks`; pedido do usuário | `ocarina-walk-design.md` 9.1; `gpu-contract-inventory.md` 7.10.33 |
| Grão segurado de 4 B como padrão (`EDEN_DIRTY_GRAIN=64` volta ao legado); é mitigação, não coerência exata | perda acima de 5% num jogo; perda de bytes a 4 B | `t4-coherence-fix-plan.md`, resumo e 4.1; `history/planner-2026-11.md` 4.1 |
| **Mitigação (4.1), no código desde `3230139` (política `contained_images`, padrão `discard`), aprovada no diff (7.10.27) e sem alarme no Ocarina e no FE:** imagem com a faixa inteira dentro de um alvo criado por clear que o cobre é apagada sem download; alarme (`LOG_ERROR` e contador) se uma leitura pela GPU tocar bytes não cobertos; exato selecionável (`contained_images=keep`). Decisão do usuário em 2026-11-11 sobre 7.10-B3 | um alarme num jogo de referência; imagem errada com `discard` e certa com `keep`; poucos bytes alcançados na medida do passo 1 | `gpu-contract-inventory.md` 7.10.10, 7.10.11 |
| O FE mira 30 FPS no console (`perf-ledger.md` 7, lido no `fefw-recomp`): a meta da praça é contra um teto de 30 | medida no console que diga outra coisa | `perf-ledger.md` 7 |
| Custo no Bananza só se afirma com método que resolva 5% em draws/s | — | `history/planner-2026-11.md` 4.1 |
| D1, T4.0 e T4.1 sempre ligados | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | solução genérica | `gpu-produced-data-plan.md`, estado do topo |
| Medir em `Release`, nos dois braços | — | `src/CMakeLists.txt` (`CMAKE_CONFIGURATION_TYPES`) |
| Ordem do trabalho: jogos que param antes do pacote de draw; ensaios de compilação no fim | pedido do usuário; perfil com o limite fora da trás | `architecture-plan.md` 5.0 |
| Binding de ponteiro nativo ligado até o limite do host; marca e sincronização por janela de 8 MiB como padrão, **confirmado pelo usuário em 2026-11-10**; a marca usa o alcance escrito provado quando existe | vídeo do Ocarina cortado ou dado atrasado visível com as janelas; FE fora do orçamento contra o pai | `gpu-contract-inventory.md` 7.9.22, 7.9.30, 7.9.34 |
| Orçamento de desempenho cumulativo contra âncora fixa; a métrica que decide é o tempo de quadro, não o tempo da trás por draw (usuário e auditoria de 2026-11-10) | — | `AGENTS.md` 4 e 7; `perf-ledger.md` |
| **Nenhuma rodada do usuário até um build em que se esperem as sombras na cabana e ≥40 FPS parado nela** (usuário, 2026-11-12, noite: "não me amole mais até aparecer as sombras e o jogo rodar a pelo menos 40 FPS na cabana") | pedido do usuário | seção 1 |
| **O `dev` compila no MSVC antes de qualquer roteiro, e o roteiro manda conferir o commit no título da janela** (2026-11-12: o `dev` ficou sem compilar desde `88a65d5` e o usuário rodou uma noite inteira no build da manhã sem saber). Quem muda um `enum` ou outro tipo num cabeçalho roda o `msvc-check --all-lines` nos arquivos que usam esse tipo, porque o modo padrão só olha as linhas mudadas | — | `history/validation-log.md`, 2026-11-12 (`0edacc7`); seção 6 (lacuna do `msvc-check`) |
| **Velocidade e compatibilidade vencem arquitetura rígida** (usuário, 2026-11-10): mitigação declarada é decisão do planejador; na dúvida entre exato e lento e relaxado e rápido, o rápido | pedido do usuário | `AGENTS.md` 1, 4 e 4.1 |
| HMMA compacto como padrão; inline só sob guarda de predicado | custo na GPU no A/B do S11 | `hmma-design.md`; `native-shader-gaps.md` S11.1 |

## 6. Aberto

O que não tem pedido nem dono está em `docs/backlog.md` (mudou para lá em 2026-11-12, Rot-D4). A ordem do desempenho
está no mapa de `perf-ledger.md`.

## 7. Retirado

| Conclusão | Por que caiu |
| --- | --- |
| "A reversão do 7.9 tirou uma correção de que o Ocarina dependia" | a reversão não toca o tradutor e o conserto do centroid nunca esteve no `dev`; a queda era o O5 (O0.18.4) |
| "Vulkan emite `OpInterpolateAtCentroid`, inclusive para FragCoord.w" como comportamento certo (S10.1) | o Vulkan não tem `FragCoord` centroid e o driver cai com a forma (O0.19.2) |
| "O WFI sela também a cauda sem report" (7.5.3 item 1) | ninguém consome o pacote, e selado no commit ele viaja num fence stub (7.5.23) |
| "Um binding nativo cai em `BindMultiRangeStorage` quando dois ponteiros são vizinhos no endereço da GPU" (7.9.20, "limite achado") | vizinhos que só se tocam não formam grupo e faixas nativas que se cruzam dão um segmento; o contador fica como guarda e deve dar zero (7.9.21 pergunta 4, 7.9.22) |
| "No FE cada binding nativo **escrito** tem 210 a 254 MiB" | o rótulo é a média de todos os bindings; o escrito é ~34 MiB por dispatch e o que cresce é o lido (7.9.9 F1) |

As anteriores: `history/handoff-planner-record.md`.

## 8. Armadilhas desta tarefa

- **Antes de concluir a causa de um custo, ache o caminho no código e a regra que recusa** (`gpu-contract-inventory.md`
  7.10.31; S13.39).
- **Opção do emulador muda o que o jogo faz** (`GPU Clocks`, 7.10.32; configuração por jogo, 7.11.15): confira o `.info`
  antes de comparar duas partidas.
- **Travada que se repete a cada partida é pipeline recusado**, não shader novo (`perf-ledger.md` 2, "P-3 refinado").
- **Dump de compute começa em `0x50`** (S15-B7): carregar no endereço gravado, ou a fase das palavras de escalonamento
  troca e tudo o que se conclui é artefato.
- A primeira partida de uma build nova compila shaders: compare a segunda.
- Para o `msvc-check` instanciar os gabaritos do cache, passar as unidades do Vulkan com `--all-lines -- <arquivos>`.

As demais (Windows, `vibeden.ps1`, regras que já estão no `AGENTS.md`): `history/handoff-planner-record.md`.

## Retirado do plano em 2026-11-23 (linhas tiradas de `plan.md` 5 na limpeza; a fonte de cada uma continua valendo)

| Conclusão | Por que caiu |
| --- | --- |
| "A reversão do 7.9 tirou uma correção de que o Ocarina dependia" | a reversão não toca o tradutor; a queda era o O5 (`ocarina-plan.md` O0.18.4) |
| "Vulkan emite `OpInterpolateAtCentroid` para FragCoord.w" como certo | o Vulkan não tem `FragCoord` centroid e o driver cai com a forma (O0.19.2) |
| "No FE cada binding nativo escrito tem 210 a 254 MiB" | o rótulo é a média de todos; o escrito é ~34 MiB por dispatch (`gpu-contract-inventory.md` 7.9.9) |
| "`C3-E1` corta ~985 polls/s de `AcquireEqual` via válvula e `C3-E2` (QMD inline) corta os ~1.650/s `fresh not met` no Ocarina" | `Wait` de 1 ms em `AcquireEqual` perde contador `N→N+1` e trava o boot (`Lote1-B1`); os ~1.650/s `fresh not met` vêm de **report 3D**, não de QMD (`draw-path-plan.md` 32.27) |
| "`C3-E4` no Bloco Crítico 3 publica `Report3D` e reativa a válvula para `AcquireGequal`" | `ProcessQueryGet` já publica `Report3D` e `OnPoll` já usa a válvula em `AcquireGequal`; os `1.052 polls/s` em `103726` são `OpAcquireEqual`, proibido por `C3-E1-B1`/`Lote1-B1` (`draw-path-plan.md` 32.89) |
| "`WaitSubmittedListCopyTick` congela F, E, R e o worker 9,26 ms por quadro" | era uma seleção de CvTrace no Combo, não uma medida por quadro; na Base essa espera é ~0,9 ms por quadro, e a fome do E é quase toda a espera forçada de fence (`PlanoCompartilhado.md`, Astra, "Opinião do planejador" 1 e "Vetor" 1) |
| "A espera forçada do acquire como tíquete (SP-T) recupera até 3,5 ms" | com as guardas de leitura e de publicação que a segurança exige, o E não recebe trabalho antes da entrega; fatia medida de 0,05 ms por quadro (`draw-path-plan.md` 32.130 e 32.131) |
| "O que enche a memória de vídeo andando é textura ASTC recomprimida" | o censo mostra `BadOverlap`; `CostlyLoad` fica estável (`gpu-contract-inventory.md` 7.10.43) |
| "A espera forçada do acquire existe por fechar um lote novo no fim da fila" | o marcador é stub em 100% das esperas e a cauda é 1 µs de 0,99 ms; a espera é de fences reais já enfileirados (`draw-path-plan.md` 32.139) |

## Retirado do plano em 2026-11-26 (o plano novo do programa estrutural; a fonte de cada linha continua valendo)

A ordem antiga (`plan.md` 1 até 2026-11-25), com o destino de cada linha: 32.115, imagem do Ocarina e lote A foram para
`plan.md` 3 (Windows); VM-1 e a revisão em lote ficaram para trás com a base nova no `main` (`draw-path-plan.md` 32.221);
o desempenho do Ocarina virou o programa estrutural (`critical-path-study.md` 10). O bloco de Carbon que estava em
`plan.md` 2 é cópia de `draw-path-plan.md` 32.184 (no registro dele).

| # | O quê | Estado e próximo passo | Com quem | Onde |
| --- | --- | --- | --- | --- |
| 1 | **Divergência `gpu_list_reads=verify` (`094916`, `>= 1.024` entradas em `86,4–97,9 s`) — Etapa 1** | Acionou "Pare se" (`32.115`); reproduzir transição em `824fb44e` vs `99a68c06` (`verify`) e isolar `4850e0a7` (`LW-2b`) vs snapshot reaproveitado; controle seguro: `gpu_written_lists=cut,gpu_list_reads=entry` | usuário (Windows) / planejador | `draw-path-plan.md` 32.115; `logs/2026-11-22-blocos1-4-99a68c0/` |
| 2 | **Desempenho do Ocarina** (base nova no `dev` e no `main` desde 2026-11-26: ~31 ms embaixo da sacada, contra 41,5 do padrão antigo; FE −5, Bananza −3, Pokopia igual; 32.221) | **Aguarda o usuário** para o novo planejamento: o estudo 3 (`critical-path-study.md` 9, hipóteses H1 a H5), sem cortes isolados antes dele | planejador | `draw-path-plan.md` 32.215 a 32.221; `critical-path-study.md` 9 |
| 3 | **Memória de vídeo andando no Ocarina (VM-1)** | **Resolvido no `dev`, medido num par** (7.10.47): com `collector_reach=skip-free` o cache fica em 5,1 a 6,1 GB andando; em `legacy` vai a 10,5 GB. VM-1-D2 `entregue` (7.10.48). Falta antes do `main`: uma partida por modo, para o custo da passada e a imagem igual | usuário | `gpu-contract-inventory.md` 7.10.47 e 7.10.48 |
| 4 | **Revisão em lote para o `main`** | Aprovados até `648b357` (`32.47`, `32.52`, `32.58`, `32.59`), diffs de 2026-11-21 (`AUD-B1`, `AUD-D1`..`D7`, `L4-0`, `L4-1`) e **Blocos Críticos 1–4** (`32.87`, `32.102`, `32.104`, `32.113`, `32.114`) | planejador | `draw-path-plan.md` 32.58–32.115 |
| 5 | **Imagem do Ocarina (sombra/cena piscando) e jogos secundários** | Política `capture_compat=on` entregue e **aprovada** (`05a568ab`, `measurement.md` 5.1); pronta para captura multi-frame no Windows (Launch em `vibeden-cli.exe` no Nsight Graphics); S17/S18/S19 e `hwopus` 100 aguardam validação Windows | usuário (Windows) | `measurement.md` 5–5.1; `windows-pending.md`; `native-shader-gaps.md` S16.43 |
| 6 | **Lote A de estabilidade geral (A1–A6, Fritchii v6.2 / Lichii)** | Entregue (`153f33f`) e **aprovado** pelo revisor (`47e1440b`, 0 `[B]`, 4 `[D]`); já compilado em `824fb44e`, falta partida de estabilidade em outros jogos | usuário (Windows) | `architecture-plan.md` 14.6–14.7; `windows-pending.md` |

Decisões tiradas de `plan.md` 4 (vencidas pela base nova no `main` ou trocadas pelo marco novo):

| Decisão | Fonte |
| --- | --- |
| **Desempenho começa por experimento** (usuário, 2026-11-22): política desligada por padrão no `dev`, sem rodada de desenho nem revisão prévia, podendo seguir a referência; com ganho medido e imagem certa promove-se (desenho curto, testes, revisão do diff em lote, A/B); sem ganho apaga-se. [B] pede o caminho até o efeito | `AGENTS.md` 4.1; `roles/planner.md` 2; `roles/reviewer.md` 1 e 2; `history/agents-record.md` 5 |
| **Custo do diagnóstico por camada** (usuário, 2026-11-23): o overlay praticamente sem impacto no FPS; `EDEN_BACK_THREAD_STATS=1` com o mínimo de custo e ainda útil; `medio`, custo médio; `full`, todo o diagnóstico sem se preocupar com desempenho. Hoje os níveis só escolhem o que se imprime: 276 sondas atrás de `BackStats::Enabled()` rodam em qualquer nível, contra 35 atrás de `BackStats::Probes`. `entregue` no `dev` (3.39), sem build do Windows | `back-thread-split-plan.md` 3.38, 3.39 |
| **Meta de desempenho no Ocarina (sacada): ~60 FPS (~16,7 ms)** — 20% acima do Fritchii `v6.0` (`c36d853`, 50 FPS), **sem caminho por jogo**; reescrita do draw em paralelo passa à frente de cortes pequenos (<3 ms/quadro não se inicia) | `draw-path-plan.md` 16; `performance-roadmap.md` 1 |
| Clang medido sem ganho, **descartado**; **PGO (SL-0) fica por último**, depois de todos os itens de desempenho, e não se propõe antes disso (usuário, 2026-11-24) | `windows-pending.md` (última linha); `critical-path-study.md` 8.6 |
| Orçamento cumulativo contra âncora fixa (`AGENTS.md` 4); FE mira 30 FPS no console; medir em `Release`; custo no Bananza pede resolução de 5% em draws/s; conferir commit no título da janela | `perf-ledger.md` 2, 7; `src/CMakeLists.txt` |
| `gpu_written_lists=cut` padrão (sem ele Bananza e Ocarina perdem imagem); escrita além da marca do binding não entra na lista (`EDEN_NATIVE_SSBO_MARK_WINDOW_MIB=0` para exato) | `gpu-produced-data-plan.md` 15.25, 15.58 |
| `macro_memory_reads=snapshot` padrão **só no `dev`** (mitigação MD-D2; para o `main` o padrão de promoção é `drain`) | `draw-path-plan.md` 28.2, 29.5 |
| `render_thread=on` (PD-2 E4–E5) é **mitigação declarada, padrão `off`** até imagem/FPS validados no Windows (exato selecionável: `lent`/`off`) | `draw-path-plan.md` 29.6–29.12, 31, 32 |
| `acquire_answer=noted`, `native_acquire_fences=quiet` e `front_publish=back-idle` são **padrões no `dev` desde `66f9a9b`** (`draw-path-plan.md` 30.7; exatos selecionáveis: `drain`, `force`, `batch`); A/B no FE/DK e revisão de `30.6` devidos antes do `main` | `draw-path-plan.md` 30.2–30.7; `speed-round.md` V9 |
| `uniform_stream_reuse=keep` (`BC-U2`) é mitigação relaxada declarada, padrão `off`, **sem ganho medido** na Base (37,2 contra 36,9 ms); a retirada está no `backlog.md` | `draw-path-plan.md` 32.92, 32.148 |
| Item de desempenho do Ocarina diz qual grandeza move (**fome do E** ou **maior estágio**, ms por quadro), a faixa prevista e o que o derruba, e ganha "previsto X, medido Y" depois da build; contador por sítio não decide | `draw-path-plan.md` 32.116; `PlanoCompartilhado.md` "Vetor" |
| `collector_reach=skip-free` (VM-1) é **mitigação declarada, padrão no `dev`**: a imagem que o coletor não pode tomar não gasta o teto de exame (exato selecionável: `legacy`); A/B contra `legacy` devido antes do `main` | `gpu-contract-inventory.md` 7.10.43 |

Retiradas que saíram de `plan.md` 5 (não enganam mais o trabalho de hoje):

| Conclusão | Por que caiu |
| --- | --- |
| "Não se sabe de que são feitos os 8 ms por leitura em `native_read_back=trap`" (32.183) | verificado no código e medido em `083231` (32.184): `DownloadMemoryForRead` pré-baixa `25,66 MiB/s` de `cpu_read_ranges` chamando ~25 `Scheduler::Finish` por leitura (`1.458/s = 333,5 ms/s`), os 6 cores do jogo enfileiram no `ExclusiveServer`, `DispatchCompute`/`AccelerateInlineToMemory` não chamam `TickWork()` e `FlushRegionForRead` chama `CatchUpRender` sem imagem nem query na faixa |
| "`native_acquire_fences=deliver`, `report_fences` ou `list_draw_on_back=owner` bastam para destravar os 31 ms com brilho certo" (32.178–32.180) | medido em `191f87a1` (`073024.zip`): `dlv` pulou `0%` (`112/s` forçadas, sempre há buffer assíncrono em voo), `rfb` moveu `245 ms/s` para `nvdrv channel suspended` e `ldo` caiu a `19–20 FPS` porque `778/818` (`95%`) dos draws de lista do Ocarina são Mesh Shaders recusados em `DrawCarried` (`317,7 ms/s` de readback síncrono) |
| "O Combo perde porque a Frente espera o R em todo dreno" (BAL, 32.160); "o BAL piorou o quadro ~3 ms" (32.164) | no mesmo build o BAL empata: 37,6 contra 37,7 ms (32.166); a piora de 32.164 era `Release` contra `RelWithDebInfo` (32.165) |
| "O plano SL leva a Base a ~28 ms e o Combo a 24 a 26 ms" (`critical-path-study.md` 8.6) | medido: Base 34,7 a 36,0 ms e Combo 37,2 ms com as cinco políticas, contra controles de 36,2 a 37,7 e 37,4 ms (`draw-path-plan.md` 32.156) |
| "`uniform_stream_reuse=keep` rende na Base" | par sem stats: 37,2 ms com, 36,9 ms sem (`draw-path-plan.md` 32.148) |
| "Na Base cortar trabalho do E quase não reduz o quadro", "o Combo chega a 42 a 48 e a 55 a 60 FPS com os Blocos Críticos" e "o escalonador de QMD na Frente é o último item" | `critical-path-study.md` 8.8: na Base o quadro acompanha o E; a distância para as referências é tempo morto, medido no kernel |
| "O lote XP leva o Combo a 27 a 31 ms" e "a forma da referência para a espera de fence e o acquire cabe numa política" | `direct` custou +15 ms e quebrou a imagem; `posted` trava antes do jogo (32.146); a camada 2 rendeu 1,3 a 2,5 ms; a referência usa um mecanismo maior (`draw-path-plan.md` 32.145) |
| "A camada 2 leva o quadro a 18 a 22 ms" | o teto de 10,6 ms da Etapa 0 supunha tirar do E toda a gravação de draw; o lado de buffers, a busca de pipeline e os handles ficam no E, como no Fritchii; sobram ~5 ms (`draw-path-plan.md` 32.136) |

Tirado de `windows-pending.md` no mesmo dia (o `main` recebeu o `dev` em `76f1eb3b` por decisão do usuário, `draw-path-plan.md` 32.221; o FE
ficou 5 ms mais rápido com a base nova, então o saldo contra a âncora não pesa; o próximo marco do `main` traz o seu portão):

| Item | Falta mostrar | Relato |
| --- | --- | --- |
| **Portão do `main`: saldo FE contra âncora `c95aa82` e A/Bs devidos** (`perf-ledger.md` 2; `env-switches.md`) | Antes de promover o `dev` ao `main`: **(1) FE na praça**, mesmo dia, `Main` vs árvore `Pai` em `c95aa82`, `base` (imagem igual, draws ±0,2%, saldo ≤10% de tempo de quadro, 0 recusas); **(2) A/Bs pendentes dos padrões virados no `dev`** (`compute_write_order`, `native_table_pointers`, `alias_copy_upload`, `front_instance_loop`, `vk_pipeline_cache`, `gpu_written_lists`, `held_write_answer`, `ring_shortcuts`, `draw_sides`, `draw_shortcuts`, `quiet_invalidations`, `guest_counter_read`, `macro_on_back`, `native_acquire_fences`, `front_publish`, `native_gpu_time`) + `gpu_list_reads=verify` (0 diferenças nos jogos com listas) e `EDEN_BACK_THREAD_STATS=1,verify` (0 `memo mismatches` CQ2). **(3) Opcional AMD:** FE na RX 9070 XT sem `Software HMMA requires`. | `perf-ledger.md` 2; `env-switches.md` |

Tirado de `windows-pending.md` em 2026-11-26 a pedido do usuário (itens velhos que as partidas de hoje já respondem):

| Item tirado | Por quê |
| --- | --- |
| **Custo novo do `stats=1`** (`back-thread-split-plan.md` 3.39) | o usuário já vê nas partidas `play` e `medio` da mesma cena que o custo não aparece depois dos primeiros 5 s (2026-11-24 e 26); fechado por observação dele |
| **VM-1 por modo** (`gpu-contract-inventory.md` 7.10.47) | `collector_reach=skip-free` foi ao `main` com a base nova (32.221) e a memória de vídeo ficou estável nas partidas de 25 e 26/11; a comparação por modo não muda decisão |
| **Políticas novas no FE e no Bananza** (`draw-path-plan.md` 30.7–34; Ocarina já validado em `824fb44e`, `critical-path-study.md` 1) | coberto pelas rodadas da base nova: FE −5 ms e Bananza −3 ms com imagem certa (`draw-path-plan.md` 32.219, 32.221); `acquire_answer=verify` fica como ferramenta, sem rodada própria |
| **Lote A de estabilidade (A1–A6, `153f33f`)** (`architecture-plan.md` 14.6) | 0 linhas das cinco vigiadas em 38 partidas de 2026-11-25 guardadas em `docs/logs/` (30 Ocarina, 6 Bananza, 2 FE), todas com o lote A no build |
| **Stats-B1 (segunda partida no mesmo processo)** (`back-thread-split-plan.md` 3.26) | entra na bateria de abrir e fechar do E1 (`critical-path-study.md` 10.7.4) |
