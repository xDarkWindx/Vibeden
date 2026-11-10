# Pedido ao planejador: Ocarina e FE funcionando juntos, FE a pelo menos ~19 FPS (2026-11-10)

Escrito pelo revisor a pedido do usuário, para abrir uma sessão nova do planejador. É um pedido, não um desenho: a escolha do
mecanismo é sua. Tudo abaixo aponta para onde a evidência está; confira no código antes de usar.

## Prompt (copiar para a sessão)

```
Você é o planejador (AGENTS.md 2). Leia AGENTS.md, docs/handoff-planner.md 1 a 3 e este arquivo:
docs/history/planner-prompt-2026-11-10.md. Comece com git fetch origin dev.

Meta do usuário, nesta ordem de importância: (1) Fire Emblem na praça a pelo menos ~19 FPS, o nível de hoje com o 7.9 revertido;
(2) Ocarina abrindo, com o vídeo de abertura inteiro e sem cair na carga; os dois no mesmo build do dev, sem chave de ambiente e
sem depender do ID do jogo (AGENTS 4).

Estado medido em 2026-11-10 (detalhe e tabelas em gpu-contract-inventory.md 7.9.14 a 7.9.17 e 7.5.19, 7.5.20):
- 4eb1959 (7.9.2, binding nativo até o limite do host) é a regressão do FE: ~20 para ~11 FPS. Bisect do usuário: c95aa82 limpo,
  4eb1959 sujo. A E1 (b908c99, 23c3614) resolveu o custo de varredura da trás e não mudou o FPS.
- O custo que sobra é o alcance ESCRITO (~34 MiB por dispatch marcam o pool como modificado pela GPU e seguram as escritas do
  jogo): só a escrita a 8 MiB leva o FE a ~17,8 FPS; escrita e leitura a 8, a ~19; 7.9 revertido (branch tempo-revert-79,
  45dca14), a 19,0-19,6. Pai limpo: 19,4-20,1. Uma partida por braço.
- O 7.9 existe porque o programa de vídeo bd700 do Ocarina grava 15,8 MiB e o teto de 8 MiB cortava a imagem
  (ocarina-plan.md O0.13.10). Com 32 MiB a faixa preta sumiu (uma rodada, build local).
- Ocarina no tempo-revert-79 caiu aos 8,5 s, na carga do cache de pipelines (log 20261109-234114_Pai_base_45dca14: 401 avisos
  "Storage buffer failed to track" e fim, sem [Policy], sem dump). É a assinatura de O0.17 e do item O5, ABERTO no dev: o conserto
  (centroid no FragCoord, braço P de O0.18) nunca entrou no dev. Hipótese do revisor: a queda é o O5, não efeito da reversão.
  O usuário suspeita que a reversão tirou uma correção; confira antes de assumir qualquer das duas.
- [B] 7.5-B2 (tardio): deadlock da espera forçada contra fence stub (7.5.19). Bloqueia o main e é candidato ao travamento do
  Ocarina depois do save (O0.18.3).

O que se pede, em ordem:
1. O5: levar o conserto do centroid ao dev pelo fluxo (desenho curto, codador, revisor). Sem isso o Ocarina não passa da carga e
   nada mais sobre ele se mede.
2. 7.9: fechar um desenho em que o binding nativo não corte o bd700 do Ocarina e o FE fique a pelo menos ~19 FPS. Caminhos
   conhecidos, nenhum decidido: (a) E2 de 7.9.11, alcance escrito provado no shader; (b) marcar como escrito só o que o programa
   alcança por outro critério; (c) um teto que sirva aos dois, que é mitigação e precisa ser declarado como tal. Medida barata
   que falta e ajuda a escolher: FE com EDEN_NATIVE_SSBO_WRITE_CAP_MIB=16 e =32 no dev atual (uma partida cada, com stats).
3. 7.5-B2: delta de desenho e correção, com o harness de progresso reproduzindo a ordem da produção.
4. Só depois: o custo por draw do 7.5 (7.5-D2) e o ~1 FPS do lado lido do 7.9.

Aceite: FE na praça, perfil base, a pelo menos 19 FPS em duas partidas alternadas contra c95aa82; Ocarina com a tela de título
inteira, zero linhas "native storage range clipped", passando da carga com o cache de pipelines em disco; FE, Bananza e Pokopia
abrindo. Enquanto o desenho do item 2 não fecha, diga ao usuário qual build ele usa para cada jogo.

Não faça: ligar comportamento por ID de jogo; mudar padrão sem A/B; mandar ao codador sem desenho revisado (AGENTS 2); tratar o
tempo-revert-79 como entrega (ele reverte também 398ccca e a E1-C, e some com o tools/storage-cache-harness).
```

## Notas do revisor para quem ler

- As leituras 7.9.14 a 7.9.17 e 7.5.20 são do revisor, sobre logs do usuário; as linhas dessas rodadas no `validation-log.md` são do
  planejador e ainda não foram escritas.
- O revisor errou a ordem de prioridade durante a sessão (foi atrás do custo do 7.5 antes de fechar o 7.9); o item 4 do pedido
  reflete a ordem certa.
