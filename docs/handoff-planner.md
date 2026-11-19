# Handoff: planejador

Atualizado: 2026-11-19 · `dev` no commit deste handoff · todas as frentes fora de UI (UI `ui/temas-v1` é de outra sessão)

## 1. Agora
- Em curso: lote de desempenho/políticas inteiro aprovado até `bf4244e` (`0 [B]` abertos). Levantamento do Fritchii v6.1/v6.2 registrado em `docs/findings.md` e itens de AMD/VRAM em `docs/backlog.md`. Desenho fechado do **Lote A de estabilidade (A1–A6)** em `docs/architecture-plan.md` 14 e enfileirado em `docs/inbox/coder.md` enquanto o usuário não compila.
- Próximo passo: codador implementa Lote A (6 commits pequenos, zero toque em `src/yuzu/`); depois revisão do diff em lote; usuário roda a bateria Windows (`render_thread=on` + `pin` + `inline`, FE `acquire_answer=verify`, Bananza, PGO MSVC e Nsight com `capture_compat=on`).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `architecture-plan.md` 14: desenho fechado do Lote A (A1–A6).
- `inbox/coder.md`: pedido do Lote A ao codador.
- `windows-pending.md`: bateria Windows e captura da piscada no Ocarina.

## 3. Aguardando validação
`windows-pending.md`: Zelda (`render_thread=verify/on`, `samples drains in a posted packet` = 0, A/Bs isolados de `pin` e `inline`), FE `acquire_answer=verify`, Bananza nos padrões novos, PGO MSVC e captura Nsight (`vibeden-cli.exe` + `EDEN_POLICY=capture_compat=on`).

## 4. Passagens em aberto
- Para codador: Lote A de estabilidade (A1–A6) · `inbox/coder.md`.
- Para revisor: nada em aberto (`inbox/reviewer.md` vazio).

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`, `tools/qt-library-harness/`).
- No A6 (`InstallCommitLimitNewHandler`), instalar via `Core::System::Impl` (`src/core/core.cpp`) para cobrir `vibeden.exe` e `vibeden-cli.exe` sem tocar `src/yuzu/`.
