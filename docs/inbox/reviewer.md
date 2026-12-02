# Pedido em aberto ao revisor

Pareceres anteriores: `critical-path-study.md` 10.159, 10.165, 10.166 e 10.177 (diffs `920f3f3..7bb688a` aprovados; `GR-B6`, `FN2-B1`, `HT3-B1`, `HT3-B2` bloqueados).

**A ler:** `critical-path-study.md` 10.178, as decisões sobre 10.177: GR-B6, FN2-B1, HT3-B1 e HT3-B2 aceitos e fechados
na forma que cada [B] pede, sem rodada nova de desenho; conferir a fidelidade no diff de GR1, FN2 e HT3. Deixas: GR-D6,
FN2-D1, FN2-D2, HT3-D1 e DC3F2-D1 adotadas; GR-D5 vira contador no GR1. Aguardando também `TEST-B1`, `BW1` e `BW2`.

**Diff pronto:** GR1 (`bf535d45`..`f873a5e1`). O mapa de bits vale também no padrão (`blanket`). Decisões do codador:
`owner` aceito e roda `blanket` com aviso; `verify` só com armadilha e flush reativo; desarme da área e limpeza só em
`verify`; o armar de imagem em `verify` também sobe a geração das áreas dos núcleos (fora do texto); `BufferBeside` à
parte; armar concorrente vira concordância contada; o desarme compara a geração do mapa.
BW1 e BW2 (`6fc7c346`..`fe939748`). Decisões do codador: estados no cache de buffers, não no livro; sem anel no BW1
(gancho da tomada só conta; revogação antes da saída por `cpu_hint`); candidatas da soltura; `quiet` também exclui página
de lista; `self` fora do registro; `no-revoke-in-flush` declarado equivalente.

TEST-B1 e FN2 (`100bfa0..0928916`, relato em `critical-path-study.md` 10.179). Conferir FN2-B1 (tabela de dono em
`streamer_owner.h`; variantes por máscara em `query_cache.h`) e FN2-D1 (`HasUncommittedFlushesAtSeat`). Decisões do
codador: `last_coalesced_fence` atômico; `CommitRenderAsyncFlushes` por ponteiro e contexto; o motivo `fence` do
`SubmitInPacket` conta também as fences que a render já enfileirava em pacote; sem lotes posicionais a linha `Fence post`
diz `post` com a parte `posted` zerada.

HT2 `verify` retirado com o HT3 (`10.176`). Páginas voláteis (10.112) aguardam F3 com os três bloqueios de 10.113.
