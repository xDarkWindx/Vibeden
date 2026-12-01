# Pedido em aberto ao revisor

Pareceres anteriores: `critical-path-study.md` 10.159, 10.165 (`10.164` bloqueado) e 10.166 (diffs `ab2eee48..8957c24` aprovados).

**A ler:**
- U4 inteiro (`6c31a7ce`..`9ac2ec5d`). Desvios do codador: quinto tipo `Image` (a posição de retirada do U3);
  a leitura de macro usa só o tipo `Report`, sem posição; o tipo é `relaxed`, publicado como a posição (leitores
  fora de E dependem da mesma publicação). Na trás, em todo modo: um `load` de byte por página por raise.
- DC3 (`48c82bb2`..`14b8e935`, 10.168). Desvios do codador: recusa `GridLimit` (fora do texto); exceção de shader
  na metade da trás posta os comandos destacados sem dispatch e relança depois; a metade da render não aplica a
  atualização da vista; o segmento depois toca mesmo com a metade de texturas falha; `dispatch_images` conta leitura
  e escrita.
- SB2 (`384a544d`..`da6e0b53`). SB2-B2 entrou sem política (10.163: vale hoje). Desvios do codador: a render e a
  fence subtraem do cache **e** dos pendentes até a posição delas (regra 2 de 10.152 lida pelo motivo, por causa do
  SB2-B1); quem comete fora da render usa `Played()`; no `positional`, baixa de leitura não adiantada também perde o
  `clean` sobre lotes pendentes (conservador); recusa de vaga vai ao lote do cache, contada; lotes do cache de queries
  fora.
- SB3 (`1ba0a3ea`..`299aa599`). O texto não nomeia a política: `submit_in_packet=off|on` é do codador. Só vale com
  a render tocando pacote postado; a espera do contador no pacote deixa de passar pelo teto (some o alarme
  `waits_without_cap` desse sítio, e a trás libera carimbos só no próximo teto).
- DC3-F1 (`c8953647`..`1f69d20d`): `ResolveTextureEntry` comum ao cache e ao post (cache igual a antes); contador
  `null_entries` além do pedido; `pages marked` e o tempo somam também em post recusado depois. **Achado (defeito
  deduzido, fora do escopo):** `IsValidEntry` do cache monta `ImageInfo` da entrada crua quando o primeiro byte não tem
  mapa; o assert de `BaseLayer` de 10.170 pode aparecer ali num caso raro.
- N2-F1 e a regra de RTTI (`245ebc41`, `e1424e56`); LR1 `batch` padrão (`6c86fe84`).
- IU1 (`dcfb0754`, `1e6352aa`). Decisões do codador: guarda `Idle` (livro não lido) recusa o inline como `Unread`;
  `EDEN_INLINE_DEFER` ou estatística Held/Full recusa como `context`; `render_marks=verify` recusa como `Marks`; `staged`
  também pula os avisos de texturas e queries; a cópia de memória passa a correr sob a trava de buffers.

- **10.168, deltas:** item 1 fecha `GR-B1..B5` (mapa por endereço virtual, mutações sob a trava com tabela de estado,
  `owner` só com armadilhas, desarme da área pela geração, `verify` antes de desarmar); item 2 decide o DC3 e
  **altera o fechamento do DC3-B1 item 3** (storage escrito não sobe a posição).

- **10.171:** LR1 `batch` padrão no `dev` com um par (A/B devido); DC3-F1 (TIC crua na trás, verificado); IU1
  altera 10.141/10.153 (shaders pela guarda de hoje, texturas só com `render_marks=ledger`).

- **10.172:** o contrato do DC3-F2 (memo das imagens escritas, molde de `rt_marked`; quando a subida da posição se
  pula) e as duas linhas a mais do IU1.

- **10.174:** LR1 com o A/B feito (padrão e `main`); N1 sem comparação no FE (critério retirado); N2-F1
  (`dynamic_cast` com `/GR-`) e a regra nova do `msvc-check`.

- **10.176 (antes do código):** o texto do FN2 (fence postada: a trás zera a marca de sinal agrupado no post; a render
  comete e enfileira sob as duas travas; `Queue` como `SubmitInPacket`) e o do HT3 (fatia adiada presa na captura,
  cópia destacada na metade de buffers, `WaitTick` sem trava na render; sai o `verify` do HT2). Para registro: DC4a não
  liberado, DC4b atrás do par do DC3, BW1 e BW2 liberados (`quiet` só com o índice de keeps por página).

Aguardando deltas de `TEST-B1` (`render_pages.h`) e `SB2-B1/B2`, além dos próximos pacotes da fila (`DC3`, `SB2`, `SB3`).

HT2 `verify` segue fora da rodada do FE. Páginas voláteis (10.112) aguardam F3 com os três bloqueios de 10.113.
