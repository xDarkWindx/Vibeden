# Handoff: planejador

Atualizado: 2026-11-12, noite (rodada de `23e3908` analisada; decisão do usuário: nenhuma rodada até sombras e 40 FPS na cabana; o `dev` voltou a compilar em `0edacc7`) · `dev` no commit deste handoff · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- **Decisão do usuário (2026-11-12, noite): nenhuma rodada nova até um build em que se esperem as sombras na cabana
  e pelo menos 40 FPS parado nela** (a referência faz 42 a 45 ali, `perf-ledger.md` 2, "Noite de 2026-11-12"). Não
  pedir partida, captura nem teste antes disso. Quando chegar a hora, o roteiro é curto: Ocarina na cabana, com captura;
  o resto só se a análise precisar.
- Em curso: **Ocarina sem sombra, sem objetos de mesh e a 27,75 FPS parado na porta da cabana** (`0edacc7`, partida
  `180606`; a referência faz 45 ali). A rodada em `0edacc7` (`native-shader-gaps.md` S15.47) mostrou três coisas.
  B2b e B3 agem, mas sem sombra e custando ~11%. Faltam os objetos de mesh: a porta, o jarro, as folhagens e o gorro.
  E dois computes não viram pipeline em todo quadro. D4 e D5 vieram (`ocarina-walk-design.md` 37).
- Próximo passo, em duas frentes, **sem rodada do usuário no meio**:
  1. **Imagem.** Codador, pela ordem de `docs/inbox/coder.md`: primeiro os dois computes (achar no dump, portar), porque a
     M0 mostrou que, sem mesh, a referência mantém a luz e a sombra (S15.47); depois o B4, passos 5 a 8, por S15.48
     (a porta e as heras). Depois do B4: o `Phi` não recuperado (S13.39, item 11), se ainda faltar algo.
  2. **40 FPS na porta: ~11 ms a menos por quadro** (`perf-ledger.md` 2, "Porta da cabana em `0edacc7`"). ~3,6 ms
     são as mitigações de shader (decisão depois do B4, S15.47). O resto é o grupo C, redirecionado pelos dados:
     - C-2 mira os ~11 mil pares por quadro que só acumulam instância;
     - C-1 fica nas esperas quietas;
     - C-3 decide as pendentes, que entregam dado.
     Desenhar C-2 primeiro (o maior volume medido), começando pelas referências (`perf-ledger.md` 6, itens 9 e 16).
     Em paralelo, CQ2 + CQ2b (refeito do memo do Fritchii, `gpu-contract-inventory.md` 7.9.37) e CQ4 no revisor, e o CQ3.
  3. **Antes de chamar o usuário:** o build inteiro passa no `msvc-check`, e o roteiro manda conferir o commit no
     título da janela antes da primeira partida.
- Também em aberto: P-2 (Ocarina andando, `ocarina-walk-design.md` 4) e a imagem do FE com o P-1, sem rodada até a
  decisão acima.
- Depois, em ordem: o `Phi` não recuperado (S13.39, item 11), pelo que faltar na imagem depois de B2b, B3 e B4; P-5 com
  perfil novo (E5 e E6 de `perf-ledger.md` 8.4 cabem num lote mecânico antes dele); desenho curto do `bench`; barreira `0x942`; 7.9-B6; M5.
- Bloqueio: nenhum para o `dev`. O `main` pode receber o marco do 7.9 quando o usuário quiser (Bananza e Pokopia não
  abriram neste build).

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
