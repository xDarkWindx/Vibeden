# Pedido em aberto ao revisor

**Desenho curto do B3, handle por `Phi` com um braço de ponto flutuante** (2026-11-12): `docs/native-shader-gaps.md`
S15.17. Uma rodada, [B] e [D]. O que mais interessa: se "braço de tipo `F32` depois de despir os casts" é estreito o
bastante (há valor `F32` que possa ser handle?); se a aceitação deve ficar atrás de política ou basta o contador; se o
sal precisa subir; e a exigência de conferir o layout das tabelas de `BRX` na sonda antes de o T3 valer. É o item com
mais chance de trazer as sombras do Ocarina.

**Rascunho de desenho do B2b, segundo modo do lowering (barreira como no-op)** (2026-11-12): `docs/native-shader-gaps.md`
S15.16 (codador, com protótipo em `tempo-s15b2b` `e135888`) e S15.18 (posição do planejador nas quatro perguntas em
aberto). Classe contrato, uma rodada. O que mais interessa: a afirmação central (o token protege a pilha do CFG do
Maxwell, não o fluxo por thread); a pergunta 3 (as 3 agregações de atômico por warp que atravessam um escopo); se as
medidas "488 com as mesmas arestas" e "1.002 lowerings iguais" sustentam "programa aceito não muda"; a política com
padrão `on`. Depois do B3.

Voltaram: S13.47 aprovado (S13d-D8: o contador por segundo não prova ausência; anotado em S13.49) e os deltas de
Walk-B5 e Walk-B6 aprovados (D2 e a janela do FrameStats ficam à espera do Windows).
