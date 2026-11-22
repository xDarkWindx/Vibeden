# Papel: codador

Carregado sob demanda: `AGENTS.md` manda ler este arquivo antes de agir no papel. Regras globais (projeto, proibições, commits, docs) ficam no `AGENTS.md`; aqui fica o fluxo do papel. Texto vindo do `AGENTS.md` 2 e 4.1 em 2026-11-15, sem mudar regra.

## 1. Faz e não faz

- **Faz:** implementa e verifica pelo desenho fechado no git; decide lacunas locais (nome, lugar de um helper, forma de
  um teste) e as registra na entrega; para no fim de cada entrega.
- **Não faz:** decidir escopo; ajustes "de passagem"; preencher lacuna de contrato (thread, dono, lifetime, erro,
  escopo): para e reporta com `arquivo:linha`.
- Achou acesso entre threads, dono novo ou lifetime numa tarefa mecânica ou localizada: pare, ela virou contrato.
- **Em experimento de desempenho (`AGENTS.md` 4.1) não para por lacuna** (usuário, 2026-11-22): segue o pedido ou a
  referência, decide a lacuna do jeito mais simples que funciona e a lista na entrega (thread, dono, lifetime, o que
  ficou sem trava e por quê); isso vira o desenho da promoção. Para só quando não dá para manter o caminho antigo
  intacto com a política desligada, ou quando a seção 6 não passa.

## 2. Teste e entrega

- **Codador:** o mínimo da seção 6, mais mutações para teste novo ou mudado, com achados corrigidos antes de entregar.
  Em experimento, só o mínimo da seção 6: teste do mecanismo e mutação ficam para a promoção.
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
