# Pedido em aberto ao revisor

Parecer do lote anterior em `critical-path-study.md` 10.105. O item 1 passa à frente dos outros (usuário, 2026-11-30).

## 1. Desserialização: rascunhos 10.125 e 10.126 e o diff do E2-2

Classe contrato (P1, sincronização entre a trás e a render) e mudança de padrão (P2). **A leva 1 já está no `dev`**
(usuário, 2026-11-30; relato, commits e desvios em 10.127): o parecer cobre o desenho e o diff juntos. Rascunho em
`critical-path-study.md` 10.125; a medida que o sustenta, em 10.108, 10.52, 10.123 e 10.124. Pede-se:
- **P1:** as três peças puras cobrem tudo o que `ExactFlushIsClean` e `TryPayloadQueryOnEngine` decidem hoje? A lista
  "Não muda" está completa? O padrão `on` no `dev` antes do A/B cabe (`AGENTS.md` 4)?
- **P2:** leitura do diff do E2-2 (`daf9035..`, 10.45; nunca revisado), que vira padrão.
- **Roteiro do supervisor:** falta alguma conferência para um agente barato não deixar passar erro de um mais barato?
- **10.126, a moldura:** as três estruturas cobrem as classes A e B da tabela? Algum sítio não cabe em nenhuma? O modelo
  único de pacote (`locked` | `map` | `verify`) basta como conferência embutida?
- **10.126, consumidor 3 (T1 a T3):** os sítios que armam textura e shader estão completos? Passar o aviso de texturas
  para depois do store muda algo que a lista "Não muda" não cobre?
- P3, X2 e X4 são experimentos de `AGENTS.md` 4.1: não pedem parecer agora.

## 2. Retirada de quatro chaves de experimento (`92c313fd`..`1ca41001`)

Classe mecânica (`critical-path-study.md` 10.108). Pré-revisão do planejador: as linhas restauradas são as de antes de
cada chave; `msvc-check` 0 achados. Pede-se uma leitura do diff por lote.

## 3. Mod `60 FPS` do FE (`tools/windows/mods/04007EF01F8AE000/`)

Dado e um script gerador, sem código do emulador. Origem e o que foi conferido: README da pasta. Pede-se: (a) ler
`make_rate_cheat.py` contra `fefw_frame_rate.cpp` da origem (`TheSneakyBadger/FEFW-Stable-with-60-FPS-Patch`,
`source-v1.7.6.14`); (b) dizer se a forma (IPS de terceiro guardado como binário, cheat gerado) cabe na regra. Deixa
proposta: [D] o carregador lê o arquivo de cheat duas vezes no Windows (`PatchManager::CreateCheatList`), então o
programa roda em dobro; o cheat deste mod é idempotente, um de alternância se cancelaria.

## 4. Páginas voláteis de buffer

Rascunho em `critical-path-study.md` 10.112, devolvido ao autor com três [B] (10.113). **Aguarde:** o desenho de F3
(10.125, "fora desta leva") pode substituí-lo.
