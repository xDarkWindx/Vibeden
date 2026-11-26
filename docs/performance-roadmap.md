# Roteiro de desempenho

O que não muda de rodada para rodada: o objetivo (1), as armadilhas (4), as dívidas (7) e as regras para não andar em
círculo (8). **O estado de hoje não mora aqui:** `handoff-planner.md` 1 e `plan.md` 1; o rumo é `critical-path-study.md`
10 (o programa estrutural); os itens e as medidas, `draw-path-plan.md` 32 em diante. O roteiro de 2026-11-16 e 17 (estado, onde o tempo
estava num quadro de ~46 ms, o caminho em passos, o que pedir ao usuário, pareceres do overlay) está no registro
`history/performance-roadmap-record.md`, rótulos 0, 2, 3, 5, 6 e 7.1 a 7.6.

| Item | Estado | Onde |
| --- | --- | --- |
| alvo | ~60 FPS (~16,7 ms) no Ocarina **embaixo da sacada** (marco de 2026-11-26), sem caminho por jogo | `plan.md` 1; 1 |
| hoje (2026-11-26) | base nova no `dev` e no `main`: ~31 ms embaixo da sacada (41,5 no padrão antigo); FE −5 ms, Bananza −3 | `draw-path-plan.md` 32.221 |
| rumo | programa estrutural E0 a E5: capturas, ciclo de vida, trás e render equilibradas, corte de lista, leitura de volta, coerência fora da trava | `critical-path-study.md` 10 |

## 1. O objetivo, em uma frase

**Ocarina na sacada 20% acima do fork mais rápido na mesma máquina, sem nenhum caminho por jogo** (`plan.md` 4).
**Referência trocada em 2026-11-17 (usuário, capturas dos quatro emuladores):** sacada: Lichii `build-341` 43 FPS
(23,3 ms), Fritchii `v5.8.4` ~35 a 37, Eglantine `nx2 rc4` 31, nós 22 a 24; praça do FE: nós ~27 (37,0 ms, com
estatísticas), Lichii 22, Fritchii 13, Eglantine 13 (portátil e compilando shaders: vale pouco). O alvo passa a
**~52 FPS, ~19,4 ms**. Hoje ~42 ms sem estatísticas: faltam ~23 ms. **O piso medido sem draw nem compute é 19,5 ms**
(`draw-path-plan.md` registro 22): o alvo pede baixar também esse piso, o que nenhum passo de 5 faz hoje. O Lichii
é rápido no Zelda sem afundar o FE: os levantamentos de sincronização, feitos no Fritchii, têm de ser refeitos nele
(leitura de macro, acquire, corte de lista, custo por draw). Ressalvas: uma captura de cada, câmera do Lichii um
pouco diferente, mods de cada um não conferidos.

**Fritchii `v6.0` (`c36d853`, 2026-11-18; captura do usuário na sacada, com o overlay dele):** 50 FPS, 20,8 ms, `low` 46,
"Limited by render", ainda preparando shaders (2%) e com **"up to 1080p", isto é, Max Resolution desligado** (o v6 o
desliga por padrão; nós medimos com ele ligado: não é o mesmo terreno). Tempo por thread, por quadro: frente 18,8 ms,
trás 19,3, **render 19,3 (a terceira thread, que grava os draws)**, jogo 12,8. **Leitura:** as três threads da GPU dele
somam ~57 ms de trabalho por quadro, o mesmo tamanho dos nossos ~56 (frente ~24, trás ~32); a diferença é que lá
correm sobrepostas e o quadro é o da mais lenta. Não fazemos o dobro do trabalho: fazemos em série. Com sobreposição
perfeita das nossas duas threads o quadro seria ~32 ms; passar disso pede dividir a trás (PD-2), como eles fizeram.
O alvo passa a ~60 FPS (o estado do Max Resolution não explica a distância: o nosso limite é a CPU, e a GPU dele está 41% ocupada). **Praça do FE no v6:** 24 FPS, 40,4 ms (frente 39,2, trás 23,6, render 40,1); nós ~27 (37,0 ms com estatísticas). Ainda à frente, por ~10%, não mais pelo dobro (o v5.8.4 fazia 13). As notas do v6 trazem
ainda: build otimizado por perfil (+6,5 FPS sozinho, lá), relógio lido sem sair do código compilado, cache de código
único para os núcleos, sombras arredondadas em degraus, threads da GPU com núcleos próprios.

O usuário joga no Fritchii se não formos generalistas **e** rápidos. Generalista quer dizer: FE, Bananza, Pokopia e
Ocarina com o mesmo código (`AGENTS.md` 4).

## 4. Armadilhas em que já caímos (cada uma custou pelo menos um dia)

1. **Captura de tela não é medida.** No mesmo ponto, sem mudar nada, as capturas foram de 22 a 27 FPS entre sessões.
   Compare só pelo CSV (`perf_report.py`), com o **mesmo nível de estatísticas** nos dois braços, na mesma sessão,
   alternando. A primeira partida de um build novo não vale (compila shaders).
2. **Diagnóstico tem efeito colateral.** O `diag_skip` de draws fazia a apresentação cair num caminho de CPU de
   10 ms e o jogo mandar um terço a menos de draws; li o empate como "o draw não é crítico" e estava errado. Antes de
   concluir de um diagnóstico, leia a linha `Back thread:` da própria partida e os draws por quadro.
3. **O nível de estatísticas muda o quadro:** ~42 ms sem, ~46 no nível 1, ~59 no completo. Custo por entrada ou por
   draw medido no nível completo está inflado. Nunca compare níveis diferentes.
4. **"Trás ocupada + esperas = quadro" fecha por coincidência.** Dos 13,4 ms de "outras threads esperando a placa",
   ~10,6 são a thread de fences, que não segura ninguém. Só duas esperas param a frente (23).
5. **Palpite não é resultado.** Previ ganho ao desligar `use_reactive_flushing`: caiu de 27 para 20 FPS e estourou a
   imagem. Escreva o número esperado antes de medir e marque como hipótese.
6. **As opções do menu já estão no melhor valor testado** (`settings-audit.md` 2). `gpu_accuracy=High` desliga a
   divisão da GPU: não é teste válido. Não gaste rodada do usuário com opção de menu.
7. **Memória unificada por leitura direta provavelmente não rende:** os dois recomps do mesmo jogo voltaram a
   espelhos na placa (`draw-path-plan.md` 24.1). Não retome UM-2 sem uma medida nossa.
8. **A nuvem não compila nem roda o que importa.** `vk_*`, `buffer_cache.h`, `texture_cache.h`, `gpu_split.cpp`,
   `maxwell_3d.cpp` só passam pelo `msvc-check` (sintaxe). O build do usuário é a primeira compilação. Não empilhe
   mais de dois lotes sem um build dele no meio.
9. **Toda mudança de comportamento precisa de uma conferência embutida** (modo `verify`, ou autoconferência com
   estatísticas completas) e de uma política que a desligue. Foi o que evitou regressão silenciosa até aqui.
10. **Docs no teto de tamanho:** `draw-path-plan.md`, `code-index.md`, `windows-pending.md` e `backlog.md` estão a
    poucos KB do limite. Antes de acrescentar, mova o que foi substituído
    (`docs_check.py archive docs/<doc>.md <rótulo>`). Rode `docs_check.py --check` **e leia a saída** antes do push:
    já subi commit com `PROBLEM` por encadear o push no mesmo comando.
11. **Subagente:** até três Sonnet ao mesmo tempo, Opus um por vez; quem roda no Sonnet não abre subagentes (`AGENTS.md` 2). Um subagente que reenvia o
    mesmo relato em laço deve ser parado. O relato dele é relato: confira no código o que for usar.
12. **Um planejador só desde 2026-11-16** (`draw-path-plan.md` 25.2): as listas escritas pela GPU (`cut`,
    `gpu-produced-data-plan.md`) e os shaders também são deste roteiro; não há com quem combinar.
13. **Dois harnesses não compilam desde antes** (`command-list`, `gpu-contract`): não conte com eles.

## 7. Dívidas que não podem ser esquecidas

- **Pareceres:** `draw-path-plan.md` 28, `gpu-produced-data-plan.md` 15.66, 7.10.38 no registro de
  `gpu-contract-inventory.md`, 7.1 (registro) e `unified-memory-plan.md` 4.4.
- **A/B antes do `main`:** todo padrão novo de 3 deve um A/B por CSV; `verify` nos outros três jogos para
  `macro_memory_reads`; Bananza e Pokopia nunca rodaram com os padrões novos.
- **AMD:** o driver cai na primeira carga do Ocarina porque o worker do Vulkan espera um pipeline por 2,3 s
  (`backlog.md`; `logs/2026-11-15-amd-perda-dbbc07c/`). Prioridade alta quando o usuário quiser jogar na AMD.
- **Pré-compilação de shaders em segundo plano, como o Fritchii** (threads `VkPrecompile`, compila sem travar; usuário,
  2026-11-16: "vamos copiar depois"): porte sem data; o que já se sabe está em `findings.md` ("A referência
  pré-compila e liga pipelines por bibliotecas?").
- **Backlog:** perfil de políticas por jogo e níveis de precisão; `perf_report.py` vigiando a configuração de
  referência (`settings-audit.md` 5, que o usuário ainda não aceitou).

## 8. Como não andar em círculo

- Antes de pesquisar ou propor, procure em `findings.md`: quase tudo o que parece ideia nova já foi medido.
- Uma hipótese, uma medida, uma decisão escrita. Conclusão que cai vira linha de **retirada** no doc, com o motivo.
- Não comece item com teto abaixo de 3 ms por quadro. Dois itens seguidos abaixo de 1 ms: pare e peça o perfil. A
  fundação (`AGENTS.md` 4.2) não entra nessa conta: o teto dela é o da fase que habilita.
- Não reabra (a proteção seletiva de E5 sob armadilhas de leitura é outro mecanismo, não reabre a opção): opções
  do menu, leitura direta de memória importada, `use_reactive_flushing`, cortes por escrita de
  registrador, cortes no preparo do draw que não sejam paralelismo.
- O que decide é o quadro do CSV no jogo. Tempo da trás por draw e contadores explicam, não decidem; na fundação
  (`AGENTS.md` 4.2) decide a grandeza direta que ela diz mover.
- Diga ao usuário o que é hipótese e o que foi medido, e admita o erro na mesma mensagem em que o encontrar.

