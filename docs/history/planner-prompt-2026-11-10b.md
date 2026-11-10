# Prompt de sessão do planejador (2026-11-10, segunda sessão do dia)

Escrito pelo planejador ao fim de uma sessão com o contexto cheio. É um ponteiro: o estado está em `handoff-planner.md`.

```
Você é o planejador (AGENTS.md 2). Comece com git fetch origin dev. Leia AGENTS.md inteiro (a seção 4.1 é nova),
docs/handoff-planner.md 1 a 5 e este arquivo: docs/history/planner-prompt-2026-11-10b.md.

Meta do usuário, inalterada: (1) Fire Emblem na praça a pelo menos ~19 FPS; (2) Ocarina abrindo, com o vídeo de abertura
inteiro e sem cair na carga; os dois no mesmo build do dev, sem chave e sem ID de jogo.

O que está no dev, só verificado na nuvem, à espera da rodada do Windows (handoff-planner.md 3, três primeiras linhas):
- O5 (09ad43f): leitura centroid de builtin vira carga contada. Aprovado (ocarina-plan.md O0.19.4, três deixas a fechar).
- 7.5, delta de 7.5-B2 (740fa48, 27b5f85, a0e7d2d): nenhuma sincronização sela a cauda. Aprovado (7.5.25). 7.5-D2 aberta.
- 7.9 (8b57186, 9f770a6): binding nativo ligado inteiro, marca e sincronização por janela de 8 MiB, ligada por padrão.
  É a primeira exceção de AGENTS.md 4.1. Bloqueado só por 7.9-B4 (gpu-contract-inventory.md 7.9.21): falta teste da
  ligação da janela; o prompt já foi entregue ao usuário para um codador de menor custo.

Como o usuário quer trabalhar (decisões de 2026-11-10):
- Trabalho mecânico e revisões de fidelidade vão para agentes mais baratos; você escreve o pedido fechado no repositório e
  um prompt curto (handoff-template.md 4.1 e 4.3), ele leva. Lote em docs/history/mechanical-lot-2026-11-10.md.
- Não dispare vários agentes em segundo plano: a conta bateu no limite de uso e perdeu trabalho sem commit.
- Mitigação declarada é aceita numa encruzilhada (AGENTS.md 4.1); a autorização vale para o caso citado.

Faça, nesta ordem:
1. Ver o que chegou no dev desde d2bcf66 (git log) e atualizar quadros e handoff: M4, 7.9-B4, a rodada.
2. Fechar as deixas 7.9-D8 a D13 numa subseção única em gpu-contract-inventory.md com as obrigações de AGENTS.md 4.1
   (o que a marca relaxa por inteiro; o atraso é até a próxima apresentação; o "limite de várias faixas" de 7.9.20 não
   se sustenta; contador parcial), e as três deixas de O0.19.4.
3. Com o zip da rodada: analisar pelo método de AGENTS.md 7, linha no validation-log, decidir com o usuário os padrões das
   duas janelas, liberar o M5 no quadro do lote. Se o FE não voltar, o plano B medido é as duas chaves de teto a 8 MiB.
4. Desenho curto, com revisão antes do codador, do alcance escrito provado (porte próprio de zortos293/Lichii nx2 d2eaae4,
   PR #816: StoreExtentAnalysis e storage_write_extent.h; resumo em 7.9.20; os arquivos de referência estão em
   docs/reference/lichii-nx2-d2eaae4/, ver docs/reference/README.md). Ele troca a janela de marca por valor exato.
5. Depois: 7.5-D2 com os contadores novos; os dois vkQueueSubmit por fence real; clip_distance_written; S11-D.

Não faça: mandar ao main antes da rodada e de 7.9-B4 fechar; tratar parecer de modelo barato sobre o 7.9 como garantia;
ligar nada por ID de jogo.
```
