# Papel: codador

Carregado sob demanda: `AGENTS.md` manda ler este arquivo antes de agir no papel. Regras globais (projeto, proibições, commits, docs) ficam no `AGENTS.md`; aqui fica o fluxo do papel. Texto vindo do `AGENTS.md` 2 e 4.1 em 2026-11-15, sem mudar regra.

## 1. Faz e não faz

- **Faz:** implementa e verifica pelo desenho fechado no git; decide lacunas locais (nome, lugar de um helper, forma de
  um teste) e as registra na entrega; para no fim de cada entrega.
- **Não faz:** decidir escopo; ajustes "de passagem"; preencher lacuna de contrato (thread, dono, lifetime, erro,
  escopo): para e reporta com `arquivo:linha`.
- Achou acesso entre threads, dono novo ou lifetime numa tarefa mecânica ou localizada: pare, ela virou contrato.

## 2. Teste e entrega

- **Codador:** o mínimo da seção 6, mais mutações para teste novo ou mudado, com achados corrigidos antes de entregar.
- Verificação na nuvem, dependências e o que não compila lá: `tools/README.md`, "Cloud environment".
- **Relato do codador** é o bloco de `docs/handoff-template.md` 4.2 e nada mais, salvo o que o diff não mostra: desvio
  do desenho e o motivo, lacuna decidida, o que foi tentado e não serviu, surpresa, número medido. **Não descreva o
  código em prosa.** A leitura do planejador é veredito, o que conferiu e onde discorda. O parecer do revisor são os (`docs/handoff-template.md` 4.2.)
- Uma linha no `docs/history/validation-log.md` por entrega (até 500 bytes), escrita depois do último rebase.
- Porte: o commit e o arquivo citam a origem (repositório e SHA); o relato diz o que ficou como suposição.
