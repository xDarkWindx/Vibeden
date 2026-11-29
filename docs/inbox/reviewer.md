# Pedido em aberto ao revisor

Parecer do lote anterior em `critical-path-study.md` 10.105. O `perf_report` segue com o planejador pelos dois
bloqueios de medição.

## 1. Retirada de quatro chaves de experimento (`92c313fd`..`1ca41001`)

Classe mecânica (apagar experimento sem ganho, `critical-path-study.md` 10.108). Pré-revisão do planejador: as linhas
restauradas são as de antes de cada chave; `msvc-check` 0 achados. Pede-se uma leitura do diff por lote.

## 2. Mod `60 FPS` do FE (`tools/windows/mods/04007EF01F8AE000/`)

Dado e um script gerador, sem código do emulador (`AGENTS.md` 4, perfil por título como dado). Origem e o que foi
conferido: README da pasta. Pede-se: (a) ler `make_rate_cheat.py` contra `fefw_frame_rate.cpp` da origem
(`TheSneakyBadger/FEFW-Stable-with-60-FPS-Patch`, `source-v1.7.6.14`); (b) dizer se a forma (IPS de terceiro guardado
como binário, cheat gerado) cabe na regra. Deixa proposta pelo planejador: [D] o carregador lê o arquivo de cheat duas
vezes no Windows (`PatchManager::CreateCheatList`, maiúsculas e minúsculas), então o programa roda em dobro; o cheat
deste mod é idempotente, mas um cheat de alternância se cancelaria.

## 3. Páginas voláteis de buffer

Classe contrato, fundação E5. Rascunho em `critical-path-study.md` 10.112. Pede-se conferir a cobertura de consumidores,
a revogação antes de mudar o dono da página e a ordem da cópia de staging entre a Trás, a Render e os limites de lote.
**Aguarde o delta:** a pré-revisão do planejador (10.113) devolveu o rascunho ao autor com três [B].
