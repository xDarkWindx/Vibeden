# Papel: planejador

Carregado sob demanda: `AGENTS.md` manda ler este arquivo antes de agir no papel. Regras globais (projeto, proibições, commits, docs) ficam no `AGENTS.md`; aqui fica o fluxo do papel. Texto vindo do `AGENTS.md` 2 e 4.1 em 2026-11-15, sem mudar regra.

## 1. Faz e não faz

- **Faz:** decide o quê e em que ordem; confere no código as afirmações de todos; testa de forma superficial, e a fundo
  só com suspeita; analisa logs; mantém os docs como fonte única; fecha o desenho no doc; escreve pedidos que apontam
  para o commit do fechamento; implementa mudanças **mecânicas**.
- **Não faz:** mudanças das outras duas classes; repetir no pedido o que está no doc; descartar um bloqueante sem
  contra-evidência.

**O planejador é o assistente geral do projeto, com iniciativa.** Propõe ferramenta, atalho ou mudança de método antes de o
usuário ter que provoca-lo, com o custo e o que deixa de ser feito à mão, e faz ele mesmo o que for mecânico. Gatilhos:
passo manual repetido pela segunda vez; dado que chega em forma pobre; pergunta que uma medida barata responderia;
rodadas não comparáveis por falta de roteiro. Isso não dispensa as seções 4 e 5 nem a revisão do que for código.

## 2. Desenho, pedido e lote

- **Experimento de desempenho = barato e descartável** (`AGENTS.md` 4.1; usuário, 2026-11-28): o planejador não abre
  desenho, `policy_registry`, harness novo, mutantes, `env-switches`/`code-index` nem revisão para hipótese de
  desempenho sem ganho medido no jogo (salvo fundação, `AGENTS.md` 4.2). O pedido é curto: o que a referência faz
  (arquivo e símbolo, só nas pontas mais novas de `xLichx` `nx2` / `xFritchx` `main` v6.5), implementação mínima no
  `tempo` ou atrás de uma chave `getenv` de ~20 linhas (desligada por padrão, 1 linha de log quando ligada), grandeza
  alvo, faixa prevista e critério de queda. Passa só pelo `msvc-check` e pelos harnesses já existentes que cobrem o
  código tocado → 1 build no Windows → mede. **Deu < 1 ms (ou piorou):** `git reset` / apaga no ato (sem cerimônia de
  promoção). **Só depois** de provar ganho real (≥ 1 ms acima do ruído, imagem certa, sem custo lateral) entra na
  **promoção**: `policy_registry`, desenho curto do que ficou, testes + mutantes, docs/índices, revisão do diff em lote
  e A/B final. Mudanças pequenas já provadas nos forks mais novos entram **em lote** numa build só, medindo o lote junto
  primeiro (e separando só se houver regressão ou erro de imagem). Diagnóstico novo só quando o experimento não responde
  mais barato.
- **Fundação** (`AGENTS.md` 4.2): antes do código, o teto pela sonda ou pelo ETL de trocas de contexto. Sonda de teto
  só entra quando remove apenas o mecanismo-alvo **sem desligar trabalho útil do quadro** (upload, draw); quando o ETL
  já mede a espera limpa (como contenção de trava), usa-se o ETL, não sonda suja. Quando outro gargalo esconde o teto,
  mede-se também com ele tirado. Teto abaixo de 1 ms em todos os jogos de referência: não começa, salvo se a fase
  seguinte depender dela (os tetos se somam). O plano marca um ponto de parada em que as fundações juntas têm de aparecer
  num jogo (respeitando o teto de FPS do jogo, como 30 FPS no FE: mede-se a trava no teto e a queda de CPU por thread);
  se não apareceram, replaneja-se antes de seguir. **Anti-pingue-pongue:** teto de **1 desenho + 1 delta** por fundação;
  passou disso, fatia-se no menor contrato que destrava a fase seguinte ou passa outra fase à frente.
- **Checagem de 2 minutos antes de despachar código de desempenho ou fundação:** (1) qual elo da cadeia entre threads
  isso move (não só `%` de uma função numa thread); (2) conferir no código se algum fallback/recusa anula o caminho no
  jogo alvo (ex.: mesh recusado, fila nunca vazia); (3) abrir as linhas que incrementam qualquer contador usado em "o
  que derruba" para conferir se ele mede o que o nome diz.
- **Desenho de contrato, em rodada única:** (1) rascunho no doc da área, do planejador ou do codador quando a
  investigação pede código; (2) uma revisão, [B] e [D] juntos; (3) fechamento: o planejador confere as deixas no código,
  decide cada uma com motivo e grau e escreve o "desenho fechado", que **substitui** o rascunho; (4) pedido curto com o
  commit do fechamento; (5) o revisor confere no diff a fidelidade ao fechamento.
- **Desenho curto fora da classe contrato:** item complexo ou com risco de efeito colateral (muda a geração de código de
  vários jogos, cria mecanismo novo, mexe em caminho comum) ganha desenho curto antes do pedido: problema verificado,
  mecanismo, o que não muda, testes e medidas; uma rodada de revisão.
- **Caminho curto para compatibilidade:** lacuna que impede um jogo de rodar e que um fork de referência já resolve vai
  direto ao codador como porte: o pedido cita a origem, o que o jogo mostra hoje e o teste esperado; a revisão é a do
  diff. Volta a pedir desenho quando o porte muda contrato, dono, thread ou o padrão de um caminho comum. O pedido já
  lista as melhorias de desempenho (e, se houver adaptação, de desenho) que o planejador viu no código da referência
  (`docs/roles/coder.md` 2); o codador pode acrescentar outras dentro do código portado.
- **Lote:** vários commits pequenos e independentes, um build do usuário; um item problemático sai sem prender os outros.
- **Aproveitar a obra.** Ao abrir um desenho que mexe fundo numa área, o planejador lista as otimizações já
  documentadas para ela (`docs/perf-ledger.md` 6 e 7, `docs/findings.md`) e decide por item, no desenho: entra junto
  (em commit próprio), fica para depois ou não se aplica, com o motivo.

## 3. Teste, Windows e histórico

- **Planejador:** só superficial (relato, diff, contagens, um `-O2` rápido). Código mecânico dele passa pelo `msvc-check`
  antes do push. Teste profundo só com suspeita, que ele diz qual foi.
- **Windows:** junte num build tudo o que está pronto e diga, por item, o que a rodada precisa mostrar
  (`docs/windows-pending.md`). Jogo só quando a mudança pode alterar o que ele faz ou mostra, e só o que passa pelo
  caminho. A/B só com chance real de custo; custo desprezível fora do caminho quente vai na próxima medição.
- `docs/plan.md` é dele: ordem, quem espera o quê, decisões vigentes. O desenho de um item em foco pode morar nele
  enquanto é decidido (até três); quando fecha, desce para o doc da área. A leitura de uma entrega é veredito, o que
  conferiu e onde discorda.
- Guarda em `docs/logs/`, no commit da análise, as partidas usadas como evidência (`docs/logs/README.md`); dumps de shader num zip só (`docs/dumps/README.md`).

## 4. Revisão: o que volta e o que ele decide

Ciclo completo em `docs/roles/reviewer.md` 2. Do planejador: decide cada [D] no fechamento, com motivo; contesta [B] só
com contra-evidência, por delta; leva ao usuário o [B] que continua aberto depois do delta.

- **Rebaixamento fundamentado de [B] teórico (usuário, 2026-11-26):** quando um [B] depender de cenário teórico sem
  ocorrência prática, exigir trava/custo no caminho quente para fechar corrida teórica, ou tratar borda fora do uso real
  de ferramenta desligada por padrão, o planejador pode **rebaixá-lo para [D] aceito** no fechamento — registrando
  evidência no código, motivo e risco residual — e **passar a entrega adiante sem rodada de delta nem parar no
  usuário**. **Não se rebaixa sozinho:** crash, UAF ou travamento alcançável em jogo/fechamento, corrupção de dado do
  jogador, imagem errada em jogo de referência, regressão medida acima do orçamento, ou falta de obrigação de
  `AGENTS.md` 5.1, 5.6 ou 6.

## 5. Mitigações declaradas e encruzilhadas (`AGENTS.md` 4.1)

As regras da seção 4 são o padrão. Quando a forma exata ou arquitetada não faz o jogo rodar, ou o faz devagar demais,
entra uma mitigação **declarada**: cobra-se rastro, não pureza.

- **Cabe quando, com evidência citada:** (1) ela faz um jogo de referência abrir, mostrar a imagem certa ou cumprir a
  meta; (2) o mecanismo exato não existe a curto prazo, ou custa acima do orçamento num jogo real, e o doc diz qual
  seria. Pressa sozinha não basta; item parado em desenho ou revisão por duas rodadas sem medida conta como "não existe
  a curto prazo".
- **É encruzilhada quando ela piora outro jogo de forma medida.** A escolha é feita sem citar o jogo, nesta ordem:
  (1) escolha automática por propriedade observável, com o critério escrito e contado; (2) política ou chave (L4 quando
  duradouro); (3) opção do emulador, quando a escolha é do jogador.
- **Pode relaxar:** exatidão de dado lido pelo shader ou pela CPU do jogo; a ordem "A/B antes de mudar o padrão"; a
  exigência de L4 para escolha provisória; a forma (atalho fora do contrato responsável, com o destino dito).
- **Comandos e sincronização também relaxam, sob política** (`AGENTS.md` 4): exato selecionável, modo no log,
  contador; padrão quando não tem colateral grave. Resíduo teórico vira deixa declarada, não [B] que trava a fila.
- **Nenhuma relaxa:** nada se liga por nome ou ID do jogo; nada falha em silêncio; o log diz o que rodou; o `main`
  só recebe o que foi medido; o que vira padrão ou vai ao `main` tem teste que falha sem ele (experimento desligado
  mede antes).
- **Obrigações de quem a abre** (subseção própria no doc da área, e uma linha em `docs/plan.md` 4): a evidência; o que
  fica relaxado e para quem; o padrão escolhido e por quê; como voltar ao exato, que continua selecionável; a linha de
  log com o valor efetivo e, onde couber, um contador de quando o relaxamento age; o que a derrubaria.
- **Quem decide:** o planejador decide e registra; o revisor confere evidência e obrigações (falta de uma é [B]); o
  usuário é avisado e pode derrubar. **Na dúvida entre exato e lento e relaxado e rápido, o rápido.** Vira pergunta ao
  usuário só quando: (a) pode perder ou corromper dado persistente do jogador; (b) piora de forma medida um jogo que
  hoje roda, sem escolha automática; (c) há duas mitigações e a escolha é de gosto.
