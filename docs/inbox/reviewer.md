# Pedido em aberto ao revisor

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo.

**Desenho do S13d (rascunho; classe contrato).** Leia `docs/native-shader-gaps.md` S13.39 (e, para o contexto da forma
A, S13.27 e S13.29). O item faz a forma A (as sombras do Ocarina: 40 dos 51 erros de pipeline por partida) cair na
tabela de textura em buffer que já existe: a contagem passa a ser a dos registros que cabem no buffer, em vez de exigir
tamanho múltiplo do passo, e o índice da tabela em buffer ganha o limite que hoje só o caminho clássico tem. Perguntas:
as três de S13.39, item 10; e se a regra de contagem e o limite cabem no contrato do tradutor sem relaxar comando.
Entrega: parecer como seção nova S13.40 e uma linha no `validation-log.md`.
