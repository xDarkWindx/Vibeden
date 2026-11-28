# Handoff: planejador

Atualizado: 2026-11-27 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **Papel por ora (usuário, 2026-11-26):** orquestrador e pré-revisor. O Neon faz os desenhos; eu despacho subagentes
  para codificar (`AGENTS.md` 2), pré-reviso a entrega no código e no branch juntado, e passo ao revisor final.
- **Ordem** em `plan.md` 1 (`critical-path-study.md` 10.57): EXP35 → `OCCL_LEAN` + `ONEF_FLUSH_E` → reuso O(1) de
  fast-UBO → `DispatchCompute` postado; PGO quando o usuário puder. Fica o que ganhar ≥ 1,0–1,5 ms acima do ruído.
- **EXP35** com o codador, com `10.54` (relaxado declarado) e `10.56` itens 1–3 (`OnCachedWrites` reordenado só com
  `collect-*`; contador sem trava no acquire).
- **E2** fechado: E2-1 e E2-3 apagados (`10.55`), E2-2 `off` como fundação. **D1-B1** segue aberto. Ocarina registrou sobreposições em cópias fora da comparação (10.67).

## 2. Leia antes de agir
- `critical-path-study.md` 10.52 a 10.57; `plan.md`.

## 3. Aguardando validação
`windows-pending.md`: A/B do EXP35 (quando entrar), PGO, imagem do Ocarina, Etapa 1 do `32.115`, jogos secundários.

## 4. Passagens em aberto
- Codador: EXP35 (`inbox/coder.md`). Neon: desenho curto de `OCCL_LEAN` + `ONEF_FLUSH_E`. Planejador: fechar a ordem da escrita e a validação do D1 (10.67).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Ocarina: só se compara embaixo da sacada com embaixo da sacada (desde `191f87a1`). Conferir `BuildType` no `.info`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão.
- As referências ativas são só as últimas versões (`xFritchx` `main` / `fritchii-v6.5`, `xLichx` `nx2`; nunca `v5.8.4`), via `add_repo`.
- Não pedir bateria de abrir e fechar jogos (usuário, 2026-11-26): confere-se no log das partidas normais.
- Script de edição que pode falhar não se encadeia com `;` antes do commit: um passo por vez.
- Pré-revisão: rodar no branch juntado `stats_sites.py --check` além dos harnesses (o E2-2 passou com 1 problema).
- Subagente que adiciona mutante: o mutante não pode tirar o uso de um parâmetro (`-Werror`); conferir que compila.
