# Papel: codador

Carregado sob demanda: `AGENTS.md` manda ler este arquivo antes de agir no papel. Regras globais (projeto, proibições, commits, docs) ficam no `AGENTS.md`; aqui fica o fluxo do papel. Texto vindo do `AGENTS.md` 2 e 4.1 em 2026-11-15, sem mudar regra.

## 1. Faz e não faz

- **Faz:** implementa e verifica pelo desenho fechado no git; decide lacunas locais (nome, lugar de um helper, forma de
  um teste) e as registra na entrega; para no fim de cada entrega.
- **Não faz:** decidir escopo; ajustes "de passagem"; preencher lacuna de contrato (thread, dono, lifetime, erro,
  escopo): para e reporta com `arquivo:linha`.
- Achou acesso entre threads, dono novo ou lifetime numa tarefa mecânica ou localizada: pare, ela virou contrato.
- **Em experimento de desempenho (`AGENTS.md` 4.1, usuário 2026-11-28): mínimo, barato e descartável.** Não cria entrada
  em `policy_registry.h`, nem harness novo, nem mutantes, nem linha em `env-switches.md`/`code-index.md`/`findings.md`
  antes da medição no Windows. Implementa o mínimo no `tempo` ou atrás de uma chave `getenv` curta (~20 linhas,
  desligada por padrão, caminho antigo intacto quando desligada, 1 linha de log quando ligada), decidindo lacunas locais
  do jeito mais simples e anotando no commit/relato curto (thread, dono, lifetime, o que ficou sem trava). Para só se
  não der para manter o caminho antigo intacto ou se o `msvc-check` falhar.

## 2. Teste e entrega

- **Codador:** fora de experimento, roda o mínimo da seção 6 mais mutações para teste novo ou mudado. **Em experimento
  de desempenho cru (antes de provar ≥ 1 ms no jogo):** roda apenas `sh tools/msvc-check/run.sh <base>` (0 achados) e os
  harnesses já existentes que cobrem arquivos tocados — **zero** harness novo, **zero** mutante novo e **zero**
  cerimônia de doc/índice até a promoção.
- Verificação na nuvem, dependências e o que não compila lá: `tools/README.md`, "Cloud environment".
- **Relato do codador** é o bloco de `docs/handoff-template.md` 4.2 e nada mais, salvo o que o diff não mostra: desvio
  do desenho e o motivo, lacuna decidida, o que foi tentado e não serviu, surpresa, número medido. **Não descreva o
  código em prosa.** A leitura do planejador é veredito, o que conferiu e onde discorda. O parecer do revisor são os (`docs/handoff-template.md` 4.2.)
- Uma linha no `docs/history/validation-log.md` por entrega (até 600 bytes), escrita depois do último rebase.
- Porte: o commit (corpo) e o arquivo citam a origem (repositório e SHA); o relato diz o que ficou como suposição.
- **Porte já entra melhorado** (AGENTS.md 4; usuário, 2026-11-15), mesmo sem pedido: alocação ou cópia por
  chamada, lock ou busca evitáveis, trabalho repetido por draw ou por quadro, o que `docs/perf-ledger.md` 6 e 7 listam
  para a área; com adaptação, também o desenho (política ou consumidor de estrutura existente, no contrato
  responsável). Dentro do código portado isso é parte do porte, não ajuste de passagem; fora dele, a regra de sempre.
  Porte fiel num commit e cada melhoria no seu, quando separáveis (bissecção; o teste mostra que a melhoria não muda o
  resultado). Melhoria que muda contrato, dono, thread ou padrão de caminho comum: pare e reporte (pede desenho). O
  relato diz o que difere da referência e por quê.
