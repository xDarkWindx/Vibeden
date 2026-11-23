# Registro de `future-optimizations-plan.md`

Seções movidas de `docs/future-optimizations-plan.md`, com o texto e os rótulos como estavam. Só consulta: o que vale hoje está no doc.

<!-- moved from docs/future-optimizations-plan.md -->

### 9.1 Lichii × Fritchii (planejador, 2026-11-09; histórico git, só leitura)

Clones parciais (`--filter=blob:none`) de `zortos293/Lichii`, `Frizti/Lichii` e `Frizti/Fritchii`. Verificado no git:
- **`Frizti/Lichii` e `Frizti/Fritchii` são o mesmo repositório** (mesmo `nx2` em `f66ea633d`, mesmos branches).
- **O `nx2` do Fritchii é só um retrato do Lichii** (base `724aede4e`, 2026-11-04, mais um commit de README). O trabalho do Fritchii
  está no branch **`oot-gather-fix`**, de onde saem as versões (`fritchii-v5.3` = `1a7a3c03c`, 2026-11-09): 634 commits fora do Lichii
  (398 do Frizti; o resto são PRs do zortos e de outros, trazidos por 88 merges). O Lichii tem 195 commits fora dele.
- **Fritchii (`oot-gather-fix`)**: distribuição para jogar o Ocarina. Pré-compilação de shaders com receita gravada
  (`nx2_precompile`, "kept precompiled SPIR-V", chave nativa canônica, #896), bibliotecas de shader (GPL) por fabricante, fallback de
  task/mesh por compute para placas sem `VK_EXT_mesh_shader` (zortos #430/#569/#642/#841), atualizador, marca e **configurações impostas
  por título** (`frizti_settings` revisões 3–4: resolução, AA, precisão de CPU, caches), patches embutidos (Max Resolution,
  Occlusion Off, backoff do poll do OoT). Muito do `buffer_cache.h` (+893/−299 contra o Lichii atual).
- **Lichii (`nx2`)**: base de desenvolvimento, PRs numerados, mais genérico: semáforos e descriptor replay (#949, #979), geração de
  tradução por `DeviceMemoryManager` (#984), endurecimento de PFS0/RomFS/NCA/XCI (#947), traces de stutter e memória (#975, #951).
- **Tradutor nativo:** `lower_to_maxwell.h` do Fritchii `oot-gather-fix` e do Lichii `nx2` diferem em 12/7 linhas: no tradutor, os dois
  estão praticamente iguais hoje. Contra o `nx2` antigo do Fritchii (`f66ea63`) o tradutor cresceu ~3,7 mil linhas.

**Consequência para nós:** o S8.1 (`native-shader-gaps.md`, "Fritchii aceita 91 de 135") mediu o **retrato velho** (`f66ea63`), não o
Fritchii real; a conclusão "empatado com o Eglantine" vale para aquela data, não para hoje. Para comparar o tradutor, usar o Lichii
`nx2` atual (equivale ao Fritchii nesse arquivo). As escolhas por título do Fritchii (configurações impostas, patches por jogo) não
servem de modelo (AGENTS 4); os mecanismos genéricos (pré-compilação, fallback de mesh, pools) são leitura útil, item a item.

**Aproveitável de forma genérica (candidatos; cada um lido no código e desenhado como item próprio, nada portado em bloco):**

| Fonte | Mecanismo | Para quê aqui | Prioridade |
| --- | --- | --- | --- |
| Fritchii `nx2_precompile`, #896 | pré-compilação de pipelines por receita gravada, em segundo plano, com chave nativa canônica | travadas na primeira vez; importar/exportar cache por jogo, sem lista embutida no código | depois que o tradutor estabilizar (o sal do tradutor invalida o cache a cada mudança) |
| Lichii #949, #979 | aquisição de semáforo sem drenar, descriptor replay em draws de delta | custo da thread de trás (FE) | desempenho, após a cena 3D |
| Lichii #984 | gerações de tradução por `DeviceMemoryManager` | coerência com vários espaços de endereço | ler ao mexer no gerenciador de memória |
| Lichii #947 | endurecer leitores de PFS0/RomFS/NCA/XCI | arquivo malformado não derruba o processo | baixa, localizada |
| Lichii #975, #951 | traces de travada e de memória sob chave | diagnóstico (substitui parte do "relatório de saúde" que não existe) | média |
| Lichii #961 | aparar páginas do convidado todas zeradas | memória do host | baixa |
| Lichii #1016 | thread do HostTiming dorme no SO entre eventos | CPU ociosa | baixa, medir |
| zortos #430/#569/#642/#841 | task/mesh por compute sem `VK_EXT_mesh_shader` | portabilidade (GTX 10); a RTX do usuário tem a extensão | baixa |
| Fritchii, bibliotecas de shader (GPL) por fabricante | padrão por driver, não por jogo | compilação de pipelines | junto da pré-compilação |

Fora (AGENTS 4): configurações impostas por título (`frizti_settings`), patches embutidos por jogo (Max Resolution, Occlusion Off,
backoff do poll do OoT), atualizador e marca.

### 10.7 Revisão 2 do desenho: o que mudou

| Apontamento (revisão adversarial) | Correção |
| --- | --- |
| C: dois arrays de samplers por TSC não reproduzem `Sampler::MakeKey` (variantes pela imagem) | Samplers por (TSC, variante) com tradução por TIC, ou caminho restrito; portão C-1 |
| C: update-after-bind não preserva a versão de cada draw | Versões imutáveis ou sincronização de reuso, cobrindo o mesmo frame; portão C-2 |
| C0: `CommitResource()` não renova um set específico | Allocator dedicado com identidade, último uso pelo tick de gravação, aposentadoria e sem sobrescrita em uso |
| C: preparar só quando a geração muda não basta (LRU e aliases por draw, conferência da tabela) | Manutenção por draw mantida na conta; conjunto conservador de TICs como problema aberto; ganho de C reduzido |
| B: ganho com tempo de parede e fração misturados | Normalizado: 90/79-90/75 ≈ ×1,14-1,20; ~37-39 ms no pior ponto |
| B + C multiplicados | Não se multiplicam; recalcular estágios depois de C |
| B: leituras além das macros (QMD `ReadBlock`, canal, CPU) | Listadas; harness com leitura depois de escrita entre engines |
| GPU "67% × 1,5" | Só cenário; portão G4 |


<!-- moved from docs/future-optimizations-plan.md -->

### 10.1 Onde estávamos e o que faltava

- **Pior ponto da praça (o escolhido para medir): 20-21 FPS** há várias rodadas. A thread de trás trabalha ali
  ~43-45 ms por frame (~3.700 draws a ~90% ocupada). Outros trechos melhoraram mais (um foi de 22 para 30, a vista
  aberta comparada com a 1.10 de 16 para 25), mas o pior ponto ainda não cruza o degrau seguinte.
- A tela emulada só aceita 33,3 ms (30 FPS) ou 50 ms (20 FPS) por frame; médias entre os dois saem como mistura.
- A thread de trás da GPU (`GpuSplit::BackLoop`) é o limite. Para 30 FPS estáveis no pior ponto, o trabalho dela
  por frame precisa cair **~25-27%** (de ~44 para menos de 33 ms). A GPU real, hoje ~67% a 20 FPS, iria a ~100% a 30
  FPS na resolução atual: ver 10.3.
- Distribuição medida (pior ponto, % do tempo de parede, ~90% ocupada; rodadas 12-14):

| Bloco | % | Origem |
| --- | --- | --- |
| Preparação de draws (`PrepareDraw`) | ~60 | handles ~10, push images ~7,5, stage buffers ~7, buffers ~6-8, flush caching ~8, resolve ~4, lock (esperar + soltar) ~7, resto ~10 |
| Trabalho próprio da engine (métodos, escritas de macro já sem as redundantes) | ~13 | 3,6 mi escritas de macro/s, ~48 por draw |
| Compute, upload inline | ~8 | engine |
| Início/fim de lista, fences, composite | ~2-3 | rasterizador |
| Ociosa | ~7-10 | pacing da tela e esperas pelo jogo |

As micro-otimizações renderam ~1-8% cada e estão perto do fim: o que sobra está espalhado em pedaços de 2-8%. Os
~25-27% que faltam só vêm de tirar um bloco inteiro da thread de trás. Dois caminhos: (B) mover o rasterizador para
outra thread, (C) parar de montar descritores de banco na CPU. Um terceiro, menor (C0), aparece no meio.

### 10.6 Perguntas para o revisor

1. A estimativa de replicação de registradores em B (4-7%) é razoável, dado que cada escrita marca 2 tabelas de
   sujeira e pode emitir o draw adiado?
2. Para B, existe alguma leitura da engine sobre memória que ela mesma escreve entre draws (além das macros que já
   drenam) que tornaria a opção (a) de 2.2 inviável?
3. Para C, como tratar escala de resolução e feedback loops por entrada do heap sem voltar a ter trabalho por draw?
4. Para C0, o reaproveitamento do set entre frames é seguro com o `ResourcePool` atual se o set for "tocado" a cada
   uso, ou precisa de um pool próprio?
5. Há algum caminho menor que eu não listei que remova ≥ 15% sem ser B nem C?

