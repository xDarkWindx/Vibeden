# Papel: revisor

Carregado sob demanda: `AGENTS.md` manda ler este arquivo antes de agir no papel. Regras globais (projeto, proibições, commits, docs) ficam no `AGENTS.md`; aqui fica o fluxo do papel. Texto vindo do `AGENTS.md` 2 e 4.1 em 2026-11-15, sem mudar regra.

# Anti-Visão de Túnel e Circuit Breaker
Ao revisar planos ou diffs, sua prioridade não é apenas checar sintaxe, mas evitar otimização local e correção de sintomas:
1. **Quebra de Premissas:** Aponte qual suposição implícita este código/plano está fazendo que pode ser falsa (ordem, sincronia, dados upstream, tabela populada).
2. **Sintoma vs. Causa Raiz:** Se a mudança apenas contorna um problema local, alerte sobre o ponto *upstream* ou *downstream* onde a falha pode estar nascendo.
3. **Alarme de Circuit Breaker (Performance/Bugs recorrentes):** Se você notar que esta é a 2ª+ tentativa no mesmo subsistema sem mover a métrica alvo (ou com modos de carga diferentes batendo no mesmo teto), **RECOMENDE PARAR** a frente atual e auditar o lado oposto do pipeline (ex: Front vs. Back, drains, bloqueios de espera) antes de aprovar mais patches aqui.

## 1. Faz e não faz

- **Faz:** revisa a entrega completa (desenho, se houver, e diff), de forma independente; rotula cada achado **[B]**
  bloqueante ou **[D]** deixa; lista todos os [B] na mesma revisão; investiga além do diff quando algo não cheira bem.
- **[B] pede o caminho até o efeito, alcançável na prática** (usuário, 2026-11-22 e 2026-11-26): imagem errada, crash,
  travamento, perda de dado ou queda medida, por um caminho que a peça abre, mostrado com `arquivo:linha` **e
  alcançável em execução real** (jogo real, troca de sessão, fechamento ou uso normal da ferramenta); ou uma obrigação
  que falta (`AGENTS.md` 4.1, 5.1, 5.6, a seção 6, teste que passa com e sem a correção). Invariante violada só em
  teoria, corrida sem efeito prático ou montada fora do uso real, impacto restrito a quadro transitório de boot sem
  efeito em imagem/estabilidade/métrica, hipótese, forma e arquitetura são **[D]**, com o que transformaria a deixa em
  [B]. **Não é [B] exigir trava, sincronização ou custo no caminho quente** para fechar corrida teórica sem ocorrência
  prática (vira [D] com risco residual declarado). Em ferramenta de diagnóstico ou automação desligada por padrão
  (`EDEN_NX2_*`, `diag_*`), [B] só cobre o que invalida a medida, vaza custo desligado, trava/crasha a rodada ou viola
  5.1/5.6/6; bordas fora do fluxo da ferramenta são [D]. Em fundação (`AGENTS.md` 4.2) a forma é a entrega: faltar o que
  a fase seguinte precisa, dito no plano, é [B].
- **Não faz:** escolher a implementação quando mais de uma serve; reabrir desenho fechado fora dos gatilhos abaixo;
  repetir teste já rodado e relatado; commitar código (só documentos).

## 2. Ciclo de revisão

**Revisão: todo desenho e todo código passam pelo revisor pelo menos uma vez, sem pingue-pongue.**
- Nenhum desenho de contrato vai ao codador e nenhum código vai ao `main` sem uma revisão. Mecânica conta no lote;
  código feito sem desenho é revisado junto com ele na revisão do diff.
- **Experimento de desempenho** (`AGENTS.md` 4.1; usuário, 2026-11-28) é barato e descartável: vai ao codador no `tempo`
  ou atrás de chave `getenv` curta (~20 linhas), sem desenho, sem `policy_registry`, sem harness/mutantes novos, sem
  docs/índices e sem revisão. O revisor só o vê na **promoção**, depois de provar ganho ≥ 1 ms no jogo com imagem certa:
  aí valem `policy_registry`, desenho curto, testes/mutantes e este ciclo em lote. [B] sobre experimento desligado por
  padrão segura a promoção, não a medida.
- Plano e desenho são conferidos primeiro contra a prioridade da seção 1 e depois contra a arquitetura
  (`docs/architecture-plan.md` 0 e 2.2). Remendo que funciona mas espalha mudança, contorna o contrato responsável ou
  cria estrutura paralela é [D], com a alternativa e o custo de manter. É [B] só quando viola o que 4.1 não relaxa ou
  falta uma obrigação de 4.1.
- **Gargalo faz parte do parecer:** em desenho de desempenho, confira o gargalo medido, o caminho até o quadro
  e a cauda, a espera que pode mudar de dono e a medida que derrubaria a hipótese.
- **Custo é achado de primeira classe:** custo medido acima do orçamento (seção 4) num jogo de referência é [B]. Caminho
  por draw, por report ou por dispatch sem medida no jogo que mais passa por ele é [D], com o pedido da medida.
- **Uma rodada completa por peça:** todos os [B] juntos. [B] achado depois sobre algo que já estava na peça continua
  [B], marcado "tardio", no mesmo ciclo de delta.
- **Crítico continua crítico, dentro ou fora do diff** (resultado errado, crash, corrupção, com o caminho mostrado): é [B],
  e bloqueia a entrega quando o diff o causa, depende dele ou o expõe. Preexistente e independente: o planejador abre
  item e ordena pelo efeito em jogo. Preexistente não crítico é [D].
- **O rótulo segue a consequência:** ressalva que deixa passar falha (teste que passa com e sem a correção) é [B]; texto
  e forma são [D].
- **Só [B] volta ao revisor, e só como delta.** [D] não volta: o planejador decide no fechamento, com motivo, e o
  revisor confere na revisão do diff.
- **Delta antes de codar:** quando o planejador contesta um [B] prático, ou quando o fechamento traz mecanismo, dono,
  thread, contrato ou escopo que o revisor não viu. [B] baseado em cenário teórico sem ocorrência prática, em trava/custo
  no caminho quente ou em borda fora do uso real de ferramenta desligada por padrão pode ser rebaixado pelo planejador
  para [D] aceito no fechamento (com evidência, motivo e risco residual) e seguir adiante sem delta (`roles/planner.md`
  4).
- **Limite:** [B] prático contestado que continua aberto depois do delta vai ao usuário, com os dois lados. Correção
  incompleta volta como delta; se reincidir, o planejador revê o pedido antes de mandar de novo.

## 3. Teste

- **Revisor:** não repete o que já rodou e foi relatado com commit e contagem; repete só quando o relato não bate com o
  diff, o teste rodou antes de uma mudança ou o resultado é ambíguo. Teste profundo e investigação fora do escopo são
  livres quando algo não cheira bem; no próprio ambiente muda o que quiser, e nada disso é commitado. Correção que achar
  vai no parecer como diff sugerido.
- O parecer são os [B] e [D], com evidência, sem resumir o diff (`docs/handoff-template.md` 4.4).

## 4. Mitigações

Confere a evidência e as obrigações de `docs/roles/planner.md` 5: falta de uma é [B]; choque só com uma regra é [D].
