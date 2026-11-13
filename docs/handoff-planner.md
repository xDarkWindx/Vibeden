# Handoff: planejador

Atualizado: 2026-11-13, manhã · `dev` no commit deste handoff · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- **Em curso: build do usuário sobre o `dev` de `def5624c`**, que junta tudo o que entrou na madrugada de 2026-11-13 sem
  passar pelo revisor (autorização do usuário; subagentes codadores conferidos pelo planejador):
  - mesh: `SHR` por 32 ou mais (`f3023d0`, `native-shader-gaps.md` S15.68), a causa das cunhas brancas;
  - sombra, candidato: conversão X8_D24 ↔ A8B8G8R8 (`bb3a0d2`, S15.69); hipótese até a rodada;
  - paridade de formas com o Fritchii no zip (`66e3bb3..da4fcc3`, S16.6) e a tabela de 180.225 elementos (`18e1f21`, S15.70);
  - CQ2 (`bbf5e42..15edb3f`, `gpu-contract-inventory.md` 7.9.41), CQ4 e CQ5 (`21a2b44`, `33f190a`, `perf-ledger.md` 9.4).
- **Ponto seguro se o build ou a imagem quebrarem pelos itens de desempenho:** `d66b4d8d` (todos os shaders, sem CQ2/CQ4/CQ5).
- Próximo passo: analisar a rodada (`windows-pending.md`: "Rodada do B4", "CQ2", "CQ4 e CQ5") · quem: planejador ·
  pronto quando: porta, heras, cesto, gorro e sombra conferidos contra a referência, e o saldo de FPS na porta.
- Depois, em ordem: revisão do revisor sobre os commits acima (o usuário encaminha); se a sombra não vier, a captura do
  Nsight descrita em S15.69; S16 P1a (reestruturação do lowering); CQ3 (Perf-B2) e CQ1; P5 do CQ2 pelos contadores.
- Bloqueio: nenhum.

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
