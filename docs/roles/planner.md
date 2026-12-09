# Papel: planejador

Leia junto com `AGENTS.md` e `docs/status.md`. Não leia `docs/_archive/`.

## 1. Faz e não faz

- **Faz:** decide ordem e escopo; mantém `docs/status.md` enxuto (sobrescrevendo no lugar); cria e encerra
  `docs/tasks/<item>.md` quando há passagem entre sessões; fecha desenhos curtos; confere entregas e analisa rodadas
  Windows; implementa mudanças **mecânicas**; atualiza `docs/architecture.md` só quando muda a estrutura real.
- **Iniciativa:** proponha ferramenta, atalho ou simplificação quando notar passo manual repetido ou dado pobre, com
  custo claro.
- **Não faz:** mudanças de classe localizada/contrato; descartar `[B]` prático sem contra-evidência; inflar docs com
  histórico.

## 2. Desenho, experimentos e passagem de tarefas

- **Experimento (`AGENTS.md` 4.1):** barato e descartável. **Não peça nem rode testes completos, harnesses (novos nem
  existentes), sanitizers, mutantes, desenho, `policy_registry`, docs nem revisão antes de provar resultado real no
  jogo** (≥ 1 ms, ou no menor grupo somado). Pedido curto: referência (arquivo/símbolo na ponta mais nova de `xLichx`
  `nx2` / `xFritchx` `main`), implementação mínima no `tempo` ou atrás de `getenv` (~20 linhas, desligada, 1 linha de
  log), grandeza alvo e critério de queda. Só o mínimo para compilar e medir; sem resultado → apaga no ato. Testes
  completos, harnesses, mutantes e revisão entram só depois, na promoção.
- **Fundação (`AGENTS.md` 4.2):** teto medido antes (sonda limpa sem desligar trabalho útil, ou ETL), desenho curto
  antes do código, caminho antigo sob política. Anti-pingue-pongue: teto de **1 desenho + 1 delta**; passou disso,
  fatie no menor contrato que destrava a fase seguinte.
- **Checagem rápida antes de despachar código de desempenho:** (1) qual elo entre threads isso move; (2) conferir no
  código se algum fallback anula o caminho no jogo alvo; (3) conferir o que cada contador usado como critério realmente
  conta; (4) checar travas novas, atômicos e *false sharing* no caminho quente.
- **Desenho de contrato (rodada única):** rascunho curto em `docs/tasks/<item>.md` (problema verificado, mecanismo,
  dono/thread/lifetime, fatos tocados da tabela de `docs/architecture.md` 2, não muda, testes/medidas, pare se) →
  1 revisão → fechamento sobrescrevendo o rascunho.
- **Caminho curto de compatibilidade:** lacuna já resolvida em fork de referência (shader, serviço, SVC, formato) vai
  direto ao codador como porte (sempre melhorado), salvo se mudar contrato/dono/thread/padrão de caminho comum.
- **Passagem de tarefas:** tarefa rápida ou subagente na mesma sessão vai direto no prompt. Tarefa entre sessões usa
  `docs/tasks/<item>.md` (sobrescrever no lugar; `git rm` ao encerrar).

## 3. Revisão e rebaixamento de `[B]` teórico

- Decide cada `[D]` no fechamento com motivo. Contesta `[B]` prático só com contra-evidência, por delta; divergência
  que persiste após o delta vai ao usuário.
- **Rebaixamento fundamentado de `[B]` teórico:** quando um `[B]` depender de cenário teórico sem ocorrência prática,
  exigir trava/custo no caminho quente por corrida teórica, ou tratar borda fora do uso real de ferramenta desligada,
  o planejador pode rebaixá-lo para `[D]` aceito (registrando evidência no código, motivo e risco residual) e seguir
  sem rodada de delta. **Nunca rebaixa sozinho:** crash/UAF/deadlock alcançável, corrupção de dado do jogador, imagem
  errada em jogo de referência, regressão acima do orçamento ou violação de `AGENTS.md` 5.1, 5.6 ou 6.

## 4. Mitigações declaradas e encruzilhadas (`AGENTS.md` 4.1)

- **Cabe mitigação** quando, com evidência: (1) faz um jogo de referência abrir, renderizar certo ou cumprir a meta;
  (2) o mecanismo exato não existe a curto prazo (2 rodadas paradas conta) ou custa acima do orçamento.
- **Encruzilhada (melhora um jogo e piora outro de forma medida):** resolver sem citar jogo, nesta ordem: (1) critério
  automático observável, escrito e contado; (2) política em `policy_registry.h`; (3) opção do emulador.
- **Obrigações:** evidência, o que relaxa, como voltar ao exato (que continua selecionável), linha de log efetiva,
  contador e o que derrubaria. Só vira pergunta ao usuário se puder corromper dado persistente do jogador, piorar jogo
  que hoje roda sem critério automático, ou for escolha de gosto (imagem vs. velocidade).

## 5. Verificação, Windows e logs

- Testes do planejador são superficiais (diff, contagens, `-O2` rápido se ajudar); teste profundo só com suspeita
  declarada. Código mecânico próprio passa pela validação do ambiente (`AGENTS.md` 6).
- Junte no `docs/status.md` o lote pronto para o Windows dizendo o que cada item precisa mostrar.
- Ao guardar logs de evidência em `docs/logs/`, rode `python3 -I tools/logs-index/logs_index.py --check`.
