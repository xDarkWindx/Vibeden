# Handoff: planejador

Atualizado: 2026-11-12 (levantamento de API, estruturas e chamadas em `perf-ledger.md` 8; estados conferidos contra os commits do dia; caixa do codador vazia, a do revisor com um pedido; desenhos de shader em curso a pedido do usuário) · `dev` no commit deste handoff · `main` em `8c35f3f` (marco do T1)

## 1. Agora

- Em curso: **Ocarina abaixo da meta e com a imagem errada.** Andando: 31,9 FPS com o contorno `GPU Clocks` em `Normal`
  (25,7 em `Boost`), 266 quedas abaixo de 25 FPS por minuto; faltam as sombras (meta: `1% low` ≥ 25, quedas perto de
  zero, e 60 FPS para a velocidade certa do jogo). O plano e o orçamento por quadro estão em `perf-ledger.md` 2, "Plano
  do quadro andando do Ocarina"; os desenhos em `ocarina-walk-design.md` (quadro no topo) e em `native-shader-gaps.md`
  S13.39.
- Próximo passo, **por quem chega primeiro** (uma coisa de cada vez; cada linha diz o que fazer quando voltar):
  1. **Rodada do usuário, uma só para B2b, B3, D4 e D5** (roteiro na seção 3, "Rodada da noite de 2026-11-12") →
     analisar: as sombras e as luzes aparecem? Quais recusas sobram por chave? Contadores das duas mitigações; D4 e
     D5 na vista parada; Bananza sem piorar. Guardar as partidas (`docs/logs/README.md`), inclusive Bananza e Pokopia.
     B3, D5 e os alvos de `BRX` estão aprovados (`d38d850`). A importação do zip de dumps está encerrada (Dump-B1
     fechado no delta, `docs/dumps/README.md` Dump.3); o codador confirma a extração nova da sonda de handles (Dump-D1)
     na próxima vez que a usar.
     **B5** (`e629322`) aprovado como extensão da mitigação (S15.39); entra na rodada (Bananza). **B4** (task/mesh):
     delta do desenho aprovado (S15.40, S15-B3 e S15-B4 fechados); passos 1 a 3 e as formas de shift aprovados como etapa
     parcial (S15.41; `0f89289..853810b`; 66 de 66 programas do zip baixam); D16 a D18 decididas (S15.42); passo 4 feito
     (`10f0c48`, S15.43, diff de rotina na caixa do revisor); passos 5 a 8 com desenho de execução (S15.44, foco em
     desempenho, pedido do usuário) no revisor; aprovado, prompt ao codador (o usuário leva), pela ordem de S15.44. Pedido do usuário (2026-11-12): adiantar desenho e implementação de todo shader que falta.
     **CQ1 e CQ2** (redesenhos de desempenho do código desde 10/11, princípio do usuário "passar o valor entre as camadas";
     `perf-ledger.md` 9; desenhos em `gpu-contract-inventory.md` 7.9.35 e 7.10.34) no revisor; CQ3 espera a medida.
  2. **Rodada do build com P-1 analisada** (`gpu-contract-inventory.md` 7.10.33). O padrão da política foi decidido pelo usuário (`nanoseconds`, seção 5); o Ocarina com
     `legacy-ticks` neste build deixa de ser necessário para decidir e fica como medida de saldo antes do `main`.
     Falta do usuário: a imagem do FE com o padrão novo (o jogo desenha menos). Do planejador, agora destravados pelos números: completar o desenho de **P-2**
     (`ocarina-walk-design.md` 4: começar pela regra da cópia que cobre), seguindo a seção 0 daquele doc. O **P-4** já tem
     os métodos identificados (seção 5, premissa revista) e espera D4 e C-R (item 3).
  3. **Desempenho do Ocarina, vista parada na saída da cabana** (`perf-ledger.md` 2, "Parado na saída da cabana";
     partida `084755`): o limite é a cadeia de comandos; com este trabalho por quadro o teto é ~37 FPS. **Ordem decidida
     em `ocarina-walk-design.md` 30:** C-R (a referência na mesma vista) decide o rumo e vem antes de qualquer desenho;
     as sombras (item 1) continuam à frente; D4 e D5 estão aprovados (pareceres 32 e 36) e entram na rodada do item 1. C-1 a C-4 sem
     desenho até C-R e D4/D5. O levantamento de 2026-11-12 (`perf-ledger.md` 8) não muda a ordem: acrescenta as escritas de
     macro em bloco ao desenho do P-4 (junto dos pares vazios), os candidatos E1 a E7 ao P-5, e corrige a leitura do laço do
     anel (8.3: o tempo próprio de `BackLoopImpl` é o spin da trás ociosa, `slept 0%`).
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

Um build do `dev`. Lugar único das pendências de Windows; a linha do `validation-log.md` de cada rodada diz o que ela validou e o
item sai daqui no mesmo commit.

| Item | Falta mostrar | Relato |
| --- | --- | --- |
| **P-1** (`356f8d6`; padrão `nanoseconds` confirmado pelo usuário) | build e linhas de log validados; Ocarina e FE rodaram (7.10.33); Bananza abre e está na velocidade do console (relato). **Falta:** a imagem do FE com o padrão novo (o jogo passa a desenhar menos: resolução, detalhe); Pokopia abrindo; antes do `main`, uma partida do Ocarina com `legacy-ticks` neste build para o saldo | `gpu-contract-inventory.md` 7.10.33 |
| **7.11, passo 1** (`4b08e36..82db15b`; B4 em correção) | Ocarina `Bc3` feito (7.11.15: rota na GPU, zero CPU, memória abaixo do crítico, quadros sem regressão). Falta: imagem (alfa, vegetação, interface); FE com `Bc3` **de fato**, depois de tirar o `Uncompressed` da configuração por jogo do FE; uma partida com `Bc1` abrindo com imagem certa; depois da correção de B4, Ocarina `Bc3` e FE com a linha `Upload path` e a trás por draw contra `c572460` (custo do staging adiado) | `gpu-contract-inventory.md` 7.11.15 |
| **PDB no deploy** (`041a316`) e `diagsession-json` | depois de um `deploy`, `vibeden.pdb` com a data do build ao lado do `vibeden.exe`; conversão de uma captura real com o `dbghelp.dll` **depois de `8c7ac8b`/`521e618`** (a leitura do Age do PDB é nova: a rodada anterior não a valida; nomes resolvidos, sem frame atribuído a módulo descarregado). Revisão aprovada (Tools.3). **Novo, sem revisão e sem rodada (`234990c`):** na mesma conversão, `ntdll.dll` e `kernel32.dll` com `symbols: ok: ...\SymbolCache\...` e frames `ntdll.dll!Função`; se sair `no pdb matches ... age`, a igualdade de idade dos PDBs `stripped` não vale e volta ao codador; o download agora é o padrão (`e` seguinte a `234990c`): a linha deve trazer `N downloaded` na primeira conversão e não na segunda | `tools/diagsession-json/README.md`; `tools/windows/README.md`; `history/tools-review-2026-11-11.md` Tools.3 |
| **S15 B2a** (`16ba3cd`; aprovado) | lote A e B1 validados no log de `d89f3c5` (S13.46). Falta do B2a: confirmar por chave que os 4 programas saíram de "native barrier cancellation exit path" (as 13 linhas da partida são de outras chaves?) | `native-shader-gaps.md` S15.10, S13.46 |
| **Janela do FrameStats** (`dcf8ee1`, deltas `56da84c` e `3012c31`; aprovados) | feito: `janela 4 s` no log de `d89f3c5` e o campo na aba Debug (usuário, 2026-11-12). Falta só, sem pressa: a linha de erro com valor inválido no arquivo de configuração e o texto do período final do D2 num log real | `ocarina-walk-design.md` 22, 23, 27 |
| **Rodada da noite de 2026-11-12** (B2b, B3, D4 e D5 aprovados) | Build do `dev`, Release. **Cache de shaders do Ocarina fora do lugar antes de cada partida do Ocarina** (as políticas mudam a tradução). (1) Ocarina, perfil `base`, cabana e campo, andando ~30 s: sombras, luzes e materiais; captura da cabana. (2) Ocarina, perfil `noshader` (as duas mitigações desligadas), mesmo trajeto: a imagem de antes, para comparar; se (1) mudou e der tempo, `nophi` e `nobarrier` separados dizem qual das duas fez o quê. (3) Ocarina, `base`, parado na saída da cabana ~30 s: linhas de D4 e D5. (4) Bananza até a caverna, `base`: nada pior que o de sempre (chão preto incluído). (5) Pokopia abrindo, `base` (falta partida guardada dele). (6) Se der: Fritchii parado na saída da cabana com `EDEN_NX2_GPU_PROFILE=1`. (7) **M0 do B4:** Fritchii na cabana e no campo, uma partida normal e uma com `EDEN_NX2_NO_MESH=1`, captura de cada (o que os draws de mesh desenham; `native-shader-gaps.md` S15.34). (8) **Perfil de CPU com as estatísticas desligadas** (usuário vai fazer): Ocarina, perfil `play`, parado na saída da cabana, ~10 s depois do aquecimento; converter com `diagsession_json.py` **antes de recompilar**; mede R1 e R2 sem a interferência das estatísticas (`perf-ledger.md` 9). Envie: `logs -Push` e as capturas | `native-shader-gaps.md` S15.24, S15.26, S15.29; `ocarina-walk-design.md` 30 |
| **B2b** (`d852da7..d8612a6`; aprovado como mitigação, S15.28) | **cache de shaders do Ocarina fora do lugar a cada troca de modo.** Ocarina, cabana e campo, perfil `base` (padrão `on`): luzes, sombras e materiais contra antes; no log, as recusas de compute das chaves `0x114996d600` e `0x114992d600` somem e aparece a linha por programa do segundo modo; depois uma partida com `EDEN_POLICY=barrier_noop_fallback=off`, para comparar a imagem. Bananza até a caverna: imagem **igual à de antes, com o chão preto que ele já tem** (usuário, 2026-11-12: o Bananza nunca esteve certo; o critério é não piorar, e dizer se algo melhorou); anotar se as 22 recusas "unclosed reconvergence scope" continuam | `native-shader-gaps.md` S15.24, S15.25 |
| **D4 e D5** (`3c7a9d3` e `9e34611`, com o delta `74c25a1`/`4a18c53`; aprovados, pareceres 32 e 36) | Ocarina parado na saída da cabana ~30 s, perfil `base`: a linha do destino dos `draw.end` (desenhou, retorno cedo por motivo, instância acumulada, instâncias por draw diferido) e a da espera forçada de fence (quieto ou não, bytes entregues); FPS contra os ~28 de `084755` (custo dos contadores) | `ocarina-walk-design.md` 30 e 31 |
| **Logs por jogo** (`docs/logs/README.md`: pelo menos duas partidas por jogo de referência) | Bananza tem 1 e Pokopia 0: guardar as próximas partidas deles que chegarem (Bananza até a caverna; Pokopia abrindo), mesmo sem item que as cite | `docs/logs/INDEX.md`; aviso do `logs_index.py --check` |
| **S13c** | build; Ocarina andando ~30 s, perfil `base`: FPS; trás por draw contra 26,6 µs (`8dc7044`) e 7.145 µs (`fe5aea3`); spans `handles`, `resolve`, `push images`; zero `Payload overflow`; linha `Single records (S13c)` com os casos de erro em zero ou quase; memória do processo; imagem igual à de `fe5aea3` menos as sombras; recusas por motivo. FE na praça contra a âncora | `native-shader-gaps.md` S13.29 |
| **7.10, passos 1 e 2 no FE** | FE feito sem alarme (19,0 FPS em `041a316`, −2% contra a manhã, sem par no mesmo dia). Falta: par com a âncora `c95aa82` no mesmo dia, antes do `main` | `history/validation-log.md`, linha de `041a316` |
| **7.10, passo 1** | Ocarina feito (7.10.15). Falta: FE na praça, `base`, contra os 19,45 de `d0ae8a1` (pode ir junto da rodada do passo 2) | `gpu-contract-inventory.md` 7.10.15 |
| **FE, saldo contra a âncora** | uma partida do pai na âncora `c95aa82` e uma do `dev` no mesmo dia (`vibeden.ps1 pai -Commit c95aa82`, uma vez; depois o pai fica lá). Cobre o passo 3 de 7.5-D2, o S13c e o que mais entrou desde `8dc7044`; antes do `main` | `perf-ledger.md` 2; `gpu-contract-inventory.md` 7.5.52 |
| **7.5-D2, passo 3** | Ocarina feito (7.5.52). Falta: triagem de valores de oclusão | `gpu-contract-inventory.md` 7.5.52 |
| **7.5-D2, custo de oclusão** | Ocarina andando ~30 s, perfil `base`, três braços: antes (`7a2499b`), só o passo 1 (`f976522`), os dois (`dev`); linha `Sample segments (7.5.32)`: reports e pacotes por segundo, drenos; fences e submits por quadro, `PrepareCounter`, `other busy`, FPS; triagem `EDEN_QUERY_SEGMENT_VALUES=1` no Ocarina e no FE (zero divergência); FE na praça contra a âncora; nada de objeto sumindo ou piscando | `gpu-contract-inventory.md` 7.5.33, 7.5.34 |
| **S13 e S13b** | build; linha `[BufferTexture] handles supported, null descriptor present`; Ocarina andando ~30 s: imagem; contagem de `Unresolved buffer-backed texture expression` (zero), `operation or type`, `needs the null descriptor` (zero), `aggregate descriptor limits`, `sampling a null view` com motivo, `rejected (no pipeline ...)`; FE abrindo; âncora do Ocarina refeita | `native-shader-gaps.md` S13.16 |
| **7.9, janelas e alcance provado** | A/B feitos (7.9.30, 7.9.34). Falta: Bananza e Pokopia abrindo; `tests.exe "[storage-write-extent]" "[store-extent]" "[storage-ranges]"` | `gpu-contract-inventory.md` 7.9.34 |
| **O5** | Ocarina feito (duas partidas passam da carga, linha presente; FE com total zero). Falta: `tests.exe "[native-interpolation]"`; total da linha no Bananza e no Pokopia | `ocarina-plan.md` O0.20 |
| **7.5, delta de 7.5-B2** | linhas presentes e zero `Query work born inside a fence commit` no FE e no Ocarina; o Ocarina passa do save (7.9.30). Falta: comparar fences e submits por quadro com 7.5.20 e a triagem de valores abaixo | `gpu-contract-inventory.md` 7.5.23, 7.5.24 |
| Build MSVC e `tests.exe "[native-shader]" "[nx2-audio]" "[native-av1]" "[upload-reorder]"` | compila o que a nuvem não compila; contagens iguais às dos relatos | relato de cada item |
| S3, S5, S6, S9, S12, O1c | sem roteiro próprio: a linha acima e a rodada do Ocarina (boot com áudio, recusas por motivo) | `history/native-shader-gaps-record.md`; `native-shader-gaps.md` S12.4; `ocarina-plan.md` O1c.1 |
| S10, S11 | Ocarina: abertura, título igual, Kokiri Forest sem queda do driver, recusas por motivo; FE, Bananza e Pokopia abrindo | `native-shader-gaps.md` S10.5, S11.1 |
| S11, A/B | `91e8ebc` contra `0456721`, mesma cena e configuração | S11.1 |
| 7.9, memória e fatos | memória do processo com as janelas; dump dos programas do FE **e da cena 3D do Ocarina** (`dump_guest_shaders`, cache de shaders do jogo fora do lugar): alcance provado e S13 | `gpu-contract-inventory.md` 7.9.18; `ocarina-plan.md` O0.20 |
| O1g | A/B gav1, ffmpeg/Cpu e ffmpeg/Gpu no vídeo do Ocarina e do Bananza; o braço Gpu deve cair em gav1 com o pacote atual | `video-plan.md` O1g.1 |
| Fim de stream (evidência) | Bananza no tutorial com e sem `EDEN_NX2_VDEC_EOS_RELEASE_NOW=1`, filtro `Service.AM:Debug` | `video-plan.md` 3 e 4 |
| G1.1 | `tests.exe "[audio-sink]"`; FE e Bananza com áudio normal | `game-notes.md` G1.2 |
| `eb1ebc0`, `964c661` | compila; FE com `EDEN_BACK_THREAD_STATS=1`: linha "Guest CPU writes" sem o campo "held without asking" | `validation-log.md`, 2026-11-09 |
| O1 (K1) | `tests.exe "[k1-kernel]"` (opt-in, pedir pelo nome) compila e passa | `ocarina-plan.md` O1.6 |
| 7.5 | triagem FE e Bananza com `EDEN_QUERY_SEGMENT_VALUES=1` (absolutos CPU e GPU, sem `Query report value not synchronized`); depois A/B FE e Bananza contra `a99d42c` com o diagnóstico desligado, com cena de pouca oclusão e a espera forçada global | `gpu-contract-inventory.md` 7.5.17, 7.5.18 |
| V1, C1 | Mario Tennis e Kirby passam dos ~41 s ou o log nomeia o codec recusado; StarFox passa do `LDSMAX`; FE e Bananza sem mudança | `video-plan.md` V1.3; `game-notes.md` C1.3 |
| A3/A4 | gates de 13.18 e 13.20; A/B FE com `cmd` desligado contra `489357f` | `gpu-produced-data-plan.md` 13 |
| `vibeden.ps1`, usabilidade | primeira execução no Windows (a nuvem não tem PowerShell): copiar o script para `vibeden-tools`; `status` com perfis numerados e as notas de cópia defasada e de perfis faltando; `run` mostra o commit e avisa de uma `EDEN_*` que o código não lê (testar com um nome errado; sem aviso nos perfis do exemplo); menu 4 aceita número; `deploy` com o emulador aberto recusa com mensagem clara | `validation-log.md`, 2026-11-10 |
| M3, chave inválida | confirmar `LOG_CRITICAL` com o nome da chave antes do aborto em `BufferCache` e `SamplesStreamer` | `history/mechanical-lot-2026-11-10.md` M3.1 e Lote.1 |

## 4. Passagens em aberto

- Para o usuário: partidas de comparação (FE num lugar tranquilo e Pokopia, perfil `base`, com o uso da GPU anotado;
  `perf-ledger.md` 2) · espera: zip de `logs -Pack`. Ocarina parado na frente da saída da cabana, ~30 s depois do
  aquecimento, sem gravar perfil, duas partidas por braço, alternando: **C-R** o Fritchii na mesma vista com `EDEN_NX2_GPU_PROFILE=1` (o que decide a meta de 2×:
  mesmo trabalho por quadro ou menos); **C-00** perfil `play` contra `base` (o custo das
  estatísticas, R1) e **C-0** `Force maximum clocks` desligado contra ligado (`perf-ledger.md` 2, "Parado na saída da
  cabana"). O perfil de CPU (P6) fica para a rodada de otimização. Sem pressa, numa rodada do Ocarina andando que já
  for acontecer: EDS3 contra EDS2 (opção do emulador; pipelines criados e quedas por minuto, `perf-ledger.md` 8.1).
- Para o codador: nada agora (`docs/inbox/coder.md`).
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
| **Velocidade e compatibilidade vencem arquitetura rígida** (usuário, 2026-11-10): mitigação declarada é decisão do planejador; na dúvida entre exato e lento e relaxado e rápido, o rápido | pedido do usuário | `AGENTS.md` 1, 4 e 4.1 |
| HMMA compacto como padrão; inline só sob guarda de predicado | custo na GPU no A/B do S11 | `hmma-design.md`; `native-shader-gaps.md` S11.1 |

## 6. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| 7.10, resolução dinâmica: porte próprio do envio pulado quando a cópia de um alias cobre a imagem nova (Eglantine `7795aac2a`) e o passo 3b (profundidade maior que a área); ~19% da trás do Ocarina andando é criar e reenviar imagem | **alta** (meta de jogabilidade: Ocarina a 22 FPS andando); contrato; é o passo **P-2** do plano, depois de P-1 e com os dados de D1 (7.10.31 corrigiu: o envio caro é o alvo `D32_FLOAT` criado num clear que não o cobre; falta saber o motivo e se há cópia que o cubra) | `perf-ledger.md` 2, "Plano do quadro andando"; `gpu-contract-inventory.md` 7.10.28, 7.10.31 |
| Add-on "dynamic fps" do Ocarina (o Fritchii o traz ligado por padrão; acerta a velocidade do jogo com FPS variável): ver como é distribuído e se cabe aqui como dado por título | baixa, depois da imagem e do quadro | `ocarina-walk-design.md` 7 |
| S13d-D5 (parecer S13.45; ponto 1 do relato): o par nulo `(0, 0)` de uma tabela em buffer faz o cache resolver o TIC 0 e o TSC 0 do jogo (pode criar uma imagem à toa); o registro único já evita isso (`BindNullRecord`). S13d-D7: o sal só invalida programas nativos; um programa Maxwell com tabela em buffer guardaria o código antigo (sem ocorrência) | baixa: sem efeito demonstrado; D5 volta se a rodada mostrar criações a mais ou imagem errada; D7 volta se aparecer um programa Maxwell nesse caminho | `native-shader-gaps.md` S13.45 |
| B2b, S15-D9: o caso "líder faz o atômico sozinho, as outras lanes leem por `SHFL` depois do join" não tem cobertura (o executor de warp roda um bloco só) | média: devida antes do `main`; a rodada do Ocarina é a primeira evidência | `native-shader-gaps.md` S15.24, S15.25 |
| `tools/msvc-check` só confere as linhas mudadas: um enumerador novo num cabeçalho não acusa os `switch` sem `default` de outros arquivos (o build do usuário quebrou em `fa976dc` por `88a65d5`; validation-log de 2026-11-12). Proposta: quando o diff muda um `enum` de cabeçalho, rodar `--all-lines` nos arquivos que têm `switch` sobre ele | média: mecânica, evita build quebrado na casa do usuário | `tools/msvc-check/README.md` |
| 7.11-D7: falta de memória ao criar as views do temporário do ASTC lança exceção em vez de cair na CPU | baixa: sem ocorrência; volta se aparecer numa placa de 8 GB | `gpu-contract-inventory.md` 7.11.14, 7.11.15 |
| Tabela do `FSWZADD` do Maxwell (`spirv_emit_context.cpp`, `fswzadd_lut_*`): os códigos 0 e 3 dão `-a-b` e `-b`; o NAK (`sm50.rs`) diz `a+b` e `b` | baixa: só deduzido, nenhum programa visto usa esses códigos; volta se um jogo do Switch 1 os usar ou quando o `FSWZADD` nativo pedir outro byte | `native-shader-gaps.md` S15.4, item 5 |
| 7.9-B6: uma escrita global que fica sem `Replace` pode cair, em execução, num descritor só lido, que não recebe marca de escrita (crítico, preexistente, independente do alcance provado) | média: crítico **só deduzido**, sem ocorrência em jogo; fica atrás do que impede jogo de rodar (`AGENTS.md` 1 e 2); contrato; sem desenho | `gpu-contract-inventory.md` 7.9.33 |
| 7.5-D2 / O7: no Ocarina um pacote de segmentos por draw leva até 44% da thread de trás; ~7 FPS ao andar | **alta** (meta 2); contrato; leitura do caminho antes do rascunho | `gpu-contract-inventory.md` 7.5.26; `ocarina-plan.md` O0.21 |
| 7.9, segundo passo da prova: `BitFieldUExtract` (metades de 16 bits), `Phi`, `SelectU32`; motivo dominante dos descritores sem prova no FE e no Ocarina | média; só com custo medido nos 480 bindings/s que ficam na janela | `gpu-contract-inventory.md` 7.9.34 |
| 7.9, alcance lido: nenhum fork resolve; fonte "observada" sem desenho | média; depende da rodada das janelas | `gpu-contract-inventory.md` 7.9.18 |
| Dois `vkQueueSubmit` por fence real (`InnerFence::Queue` e depois `FlushCommands`), o segundo quase sempre vazio | média; localizada, com medida | `gpu-contract-inventory.md` 7.5.22, "Fora do diff" |
| `clip_distance_written` é `static` no cabeçalho (uma cópia por unidade, corrida entre threads que traduzem); frontend Ampere direto lê centroid como centro sem contar | baixa; localizadas | `ocarina-plan.md` O0.19.1, "Fora do diff" |
| `BindComputeStorageBuffer` liga os bits `enabled` e `written` antes do `return` de "cbuf index is not enabled": o dispatch usa o `Binding` do dispatch anterior naquele índice (verificado; preexistente, vem do upstream) | média; localizada, sem pedido | `gpu-contract-inventory.md` 7.9.21, "Fora do diff", e 7.9.22 |
| **Ocarina sem sombras e com materiais chapados (usuário, 2026-11-11, duas capturas da mesma cabana: Fritchii v5.7 contra `e96dfaa`; guardadas em `docs/logs/2026-11-11-710-keep-e96dfaa/`, `anexo-cabana-*.jpg`):** são os programas recusados (S13d, forma A: 54 programas, todos de sombra; 46 a 57 draws por quadro sem pipeline). Imagem errada vem antes de velocidade (`AGENTS.md` 1) | **alta**; S13d `aprovado` e validado (S13.46: a forma A traduz, a sombra não aparece); os suspeitos são B2b, B3 e B4 (S15), na rodada da noite; o que sobrar está em S13.39, item 11 | `native-shader-gaps.md` S13.39; `perf-ledger.md` 2, "P-3 refinado" |
| **Ocarina, cena 3D lavada (O6):** 152 programas do dump recusados no handle de textura; resolvido o handle, 129 param em profundidade e `ColorArray2D` no caminho em buffer (S13b) | **alta** (meta 2) | `native-shader-gaps.md` S13.1, S13.2; `ocarina-plan.md` O0.20 |
| 7.11, o que ficou fora do passo 1: envio por camada de arrays ASTC de 64 MiB ou mais (Eglantine `e4a2b2e`, muda o rastreio de escrita); `astc_decoder.comp` mais barato (zortos `d590d51`); varredura de opacidade para BC1; teto de temporários em voo; caso AMD de mips irregulares (7.11-D5) | cada um com a medida que o faz entrar; decidem depois da rodada do passo 1 | `gpu-contract-inventory.md` 7.11.11, 7.11.1, 7.11.3 |
| Otimizações do Fritchii e do Lichii candidatas a porte (25 itens levantados; o primeiro é o `FlushCommands` que não submete vazio, +17 linhas) | para a rodada de otimização, depois do S13c | `perf-ledger.md` 6 |
| Medição: P1 a P6 (relatório por quadro, espera por thread, repartir o `other busy`, modo só de quadros, perfil de CPU do usuário) | **alta para P6 e P3** (o `other busy` é o segundo custo do Ocarina, sem repartição); o resto média | `perf-ledger.md` 4 |
| Relatório `Native storage bindings`: "buffer downloads queued" dá ~2^64 bytes por relatório no FE (contador dando a volta) | média; localizada; número impossível em diagnóstico (`AGENTS.md` 5.1) | `gpu-contract-inventory.md` 7.9.30 |
| View nula substituta (dispositivo sem `nullDescriptor`) não tem a dimensão nem o array do descritor: todas as posições são criadas como 1D (preexistente) | baixa: não afeta a máquina do usuário; outros consumidores do substituto não auditados | `native-shader-gaps.md` S13.7 |
| `query-publication-harness`: a mutação `flags-or-not-atomic` sobrevive (preexistente, vista na base `7a2499b`) | baixa; falta o caso que a derrube | `gpu-contract-inventory.md` 7.5.33 |
| 7.5-B11: `IfEqual` e `IfNotEqual` com dois operandos que são queries ainda não publicadas encerram o render condicional do host e o draw sai sem comparação (preexistente) | média: crítico só deduzido; sobe se o Ocarina usar esses modos (falta contador por modo) | `gpu-contract-inventory.md` 7.5.39, 7.5.40 |
| `UpdateRenderTargets` descarta as marcas de um alvo existente pelo clear usando só a geometria (`IsFullClear`), sem olhar canais, aspectos nem qual alvo o clear escreve (7.10-D5; preexistente, deduzido) | baixa: sem ocorrência medida | `gpu-contract-inventory.md` 7.10.7 (B1), 7.10.8 |
| **Auditoria das opções do menu (usuário, 2026-11-11):** o que cada opção gráfica e de sistema muda no nosso fluxo; quais não fazem mais nada, quais se anulam (caso medido: `accelerate_astc=Gpu` sem efeito com `astc_recompression=Bc3`) e quais mudam o diagnóstico. Saídas: tabela opção por opção com o código que a lê; uma **configuração de referência** para as rodadas de medida; `perf_report.py` avisando quando a partida foge dela | média: uma opção trocada já custou dois dias de diagnóstico (7.10.24) | `gpu-contract-inventory.md` 7.10.24 |
| Sugestão de configuração por comportamento observado e perfil recomendado por título (`AGENTS.md` 4, regra de 2026-11-11): sem desenho. Primeiro caso candidato: avisar quando o coletor de texturas aperta com memória de vídeo sobrando | média: ajuda quem tem 8 GB e quem distribui | `AGENTS.md` 4; `gpu-contract-inventory.md` 7.10.3 |
| `JoinTextureInfo` não remapeia o `descriptor_index` das instruções do vértice B (preexistente; o S13c passa a recusar o caso que o expõe) | baixa: programa de dois vértices com textura de tabela é raro | `native-shader-gaps.md` S13.31 (S13c-B3), S13.33 |
| Chaves da E1-C e `EDEN_NATIVE_SSBO_MARK_EXTENT`: apagar (M5, liberado) | mecânica | `history/mechanical-lot-2026-11-10.md` M5 |
| VIC-B1 a VIC-B8: defeitos de correção do VIC e da apresentação, preexistentes | **alta** (`AGENTS.md` 2, "crítico continua crítico"); sem pedido; palpite comum no fim da seção | `video-plan.md` 7 |
| Fim de stream e reinício (V-d, V-e, V-f), com desenho; inclui a imagem ociosa do Bananza | média; espera a rodada do Bananza | `video-plan.md` 3 e 4 |
| 7.1, problema A (download antigo sobre escrita pendente); H1-b (`ObtainCPUBuffer` sem marca); resíduo do T4.3 | contrato; sem data | `t4-coherence-fix-plan.md` 2, 11.5.1, 11.5.5 |
| 7.8: mudar o dono do `Composite` (precondição de mexer no dono do scheduler); ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl`, e a GPU morre antes do `Host1x` (hipótese) | sem desenho; latente | `gpu-contract-inventory.md` 7.8; `frame-stats-design.md` 8.4 |
| S11-D: `Workgroup` na interface do `OpEntryPoint` com SPIR-V 1.3, preexistente | decidir pedido localizado | `native-shader-gaps.md` S11.2 |
| S10-D: anchor `gather-half-order-swapped` com zero ocorrências | decidir pedido mecânico | `native-shader-gaps.md` S10.5, S11.2 |
| Barreira com cancelamento (`0x942`) e ISBERD de task/mesh | pedem desenho próprio | `native-shader-gaps.md` S12; `ocarina-plan.md` O0.16 |
| Observações de log sem item: as do Ocarina (nifm 101, assert de formato 0, e outras) e as leituras de memória não mapeada ("Unmapped Device ReadBlock") no FE e no Bananza | não analisadas; preexistentes | `ocarina-plan.md`, "Observações dos logs sem item"; zips `...232922`, `...235302` |
| O log descarta o que chega antes de `Log::Initialize` (dica: inicializar antes de construir o `System`, ou um buffer de mensagens precoces despejado na inicialização) | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B; G residual abaixo de 4 B | medição; declarado | `t4-coherence-fix-plan.md` 4.1 |
| Mecânicas baixas: comentários do código que citam seções movidas para `history/` (S1, S1.3, S4, S7.1); `tools/qmd-harness` sem `run.sh` nem README; G4 `[udp-local]`; `svc_generator.py` fora de sincronia; renome (instalação nova e portátil) | baixa | `AGENTS.md` 6 e 10; `test-suite-health.md` T1.7; `ocarina-plan.md` O1.2 |
| Observações e itens de baixa prioridade sem pedido: S2 (`INC`/`DEC` de `RED`/`ATOM`, pedido pronto); medida integral do SPIR-V de `c2f00` e `dda00`; rota NI do puller (não implementar pelo rascunho); Kirby `Pin count imbalance`; Pokopia com carga de ~66 s e Bananza com travadas em `High` | baixa | `native-shader-gaps.md` S2.2, S11.1; `gpu-produced-data-plan.md` 13.14; `game-notes.md` G2.1; `history/planner-2026-11.md` 4.1 |

## 7. Retirado

| Conclusão | Por que caiu |
| --- | --- |
| "O custo do 7.9 se resolve na contabilidade e no alcance escrito" | a E1 tirou a contabilidade do perfil e o FPS não mudou; o custo é o alcance, dos dois lados (7.9.14, 7.9.18) |
| "A reversão do 7.9 tirou uma correção de que o Ocarina dependia" | a reversão não toca o tradutor e o conserto do centroid nunca esteve no `dev`; a queda era o O5 (O0.18.4) |
| "Vulkan emite `OpInterpolateAtCentroid`, inclusive para FragCoord.w" como comportamento certo (S10.1) | o Vulkan não tem `FragCoord` centroid e o driver cai com a forma (O0.19.2) |
| "O WFI sela também a cauda sem report" (7.5.3 item 1) | ninguém consome o pacote, e selado no commit ele viaja num fence stub (7.5.23) |
| "Um binding nativo cai em `BindMultiRangeStorage` quando dois ponteiros são vizinhos no endereço da GPU" (7.9.20, "limite achado") | vizinhos que só se tocam não formam grupo e faixas nativas que se cruzam dão um segmento; o contador fica como guarda e deve dar zero (7.9.21 pergunta 4, 7.9.22) |
| "No FE cada binding nativo **escrito** tem 210 a 254 MiB" | o rótulo é a média de todos os bindings; o escrito é ~34 MiB por dispatch e o que cresce é o lido (7.9.9 F1) |

## 8. Armadilhas desta tarefa

- **Dump de shader que chega vai para o zip único** (usuário, 2026-11-12; `docs/dumps/README.md`):
  `python3 -I tools/dumps/shader_zip.py add <origem> <zip>` no commit em que é recebido ou usado; nada de zip ao lado.
  Ao encerrar um item de shader (implementado **e** validado no Windows), tirar os programas dele com `drop`, depois de
  conferir que o caso de teste do repositório cobre a forma. Hoje nenhum item de S13 a S15 está `encerrado`: nada saiu.
- **Guardar o log é parte de analisar a rodada** (usuário, 2026-11-12; `AGENTS.md` 2, "Histórico para voltar atrás";
  `docs/logs/README.md`): toda partida que a análise cita vai para `docs/logs/` no commit da análise, com a linha no
  `README.md` de lá, e o commit só sai depois de `python3 -I tools/logs-index/logs_index.py --check` sem `PROBLEM`.
  Não guardar duplicada, irrelevante nem defeituosa. Perfis de CPU e anexos (capturas, outras evidências) entram do
  mesmo jeito, na pasta da rodada; captura de tela **recortada na janela do jogo** antes de guardar. Caso que motivou: a partida do Bananza de `d89f3c5`, citada em
  S13.46 pelas 22 recusas, ficou fora do repositório até a limpeza de 2026-11-12.

- **Antes de concluir a causa de um custo, ache o caminho no código e a regra que recusa.** Em 2026-11-11 o planejador
  atribuiu os envios caros do Ocarina a um caso dos forks sem olhar o contador: o envio era de um alvo criado em clear,
  por outro motivo (`gpu-contract-inventory.md` 7.10.31). O mesmo dia mostrou o caminho certo: ler a mensagem de erro,
  abrir a linha que a gera e a que vem depois (a forma A era recusada por uma regra de tamanho, S13.39).
- **Opção do emulador muda o que o jogo faz.** `GPU Clocks` mudou a criação de imagens em 3,6 vezes (7.10.32); a
  configuração por jogo anulou uma opção global sem aviso (7.11.15). Confira as opções de cada partida no `.info` antes
  de comparar duas.
- **Travada que se repete a cada partida não é shader novo:** é pipeline recusado, que não entra no cache
  (`perf-ledger.md` 2, "P-3 refinado"). `Total Pipeline Count` igual entre partidas é o sinal.

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores; perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1`.
  O `status` (e o menu) avisa quando a cópia difere do script da árvore e quais perfis do exemplo faltam no config local.
- `vibeden.ps1 tests` usa `TestBuildDir` e `TestFilter` do config; um `vibeden.local.psd1` antigo cai nos padrões.
- A primeira partida de uma build nova compila shaders: compare a segunda. No Ocarina, sem o cache de pipelines em disco a
  abertura demora e a queda vem minutos depois.
- `semtitulo` no nome do CSV de quadros: o jogo foi carregado pelo `main`, sem NACP.
- Vários agentes em segundo plano ao mesmo tempo esgotam o limite de uso da conta e morrem sem commit: um de cada vez.
- Para o `msvc-check` instanciar os gabaritos do cache, passar as unidades do Vulkan com `--all-lines -- <arquivos>`.
