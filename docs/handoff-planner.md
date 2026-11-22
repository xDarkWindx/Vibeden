# Handoff: planejador

Atualizado: 2026-11-22 · `dev` no commit deste handoff · todas as frentes fora de UI (`ui/temas-v1` é de outra sessão)

## 1. Agora
- **SP-T (`draw-path-plan.md` 32.119 §3, 32.120, 32.121):** a espera forçada do acquire como tíquete. O parecer 32.120
  bloqueou (SP-T-B1 a B3, aceitos); o delta 32.121 está com o revisor (`inbox/reviewer.md`). Com ele o passo encolhe:
  nada lê a palavra com o tíquete pendente e a espera só se sobrepõe a um despacho (previsto −1 a −3 ms, hipótese).
  Opt-in; padrão segue `quiet`.
- **SP 1A e 1B** `parado` (SP-B1 a SP-B4, 32.117). **Etapa 0 lida (32.119 §1):** 37,5 → 26,9 → 18,6 ms.
- **VM-0 (`gpu-contract-inventory.md` 7.10.38):** entregue em `13b66f8a`; a leitura achou o censo em bytes do jogo e
  não no tamanho que o coletor contabiliza: delta VM-0-D1 com o codador (`inbox/coder.md`). Depois: diff ao revisor
  e a partida andando no Windows.
- **Etapa 1 do `32.115`** (divergência `094916` em `gpu_list_reads=verify`): segue aberta, com o usuário.
- Próxima ação: ler o parecer do delta 32.121 e fechar o desenho do SP-T (modelo 4.5); ler o delta VM-0-D1 e mandar o
  diff da VM-0 ao revisor; abrir o desenho da camada 2 do SP (por que o E do Combo não cai).
- Bloqueio: nenhum.

## 2. Leia antes de agir
- `draw-path-plan.md` 32.116 a 32.121; `PlanoCompartilhado.md`, seção "Vetor".
- `docs/logs/2026-11-22-etapa0-99a68c0/` (tetos) e `docs/logs/2026-11-22-blocos1-4-99a68c0/` (controles e perfis).

## 3. Aguardando validação
`windows-pending.md`: Etapa 1 e Etapa 2 do `32.115`; 7.10.37 com VM-0; FE `acquire_answer=verify`; Bananza; Nsight
`capture_compat=on`.

## 4. Passagens em aberto
- Para codador: VM-0-D1 (`inbox/coder.md`).
- Para revisor: delta do SP-T, 32.121 (`inbox/reviewer.md`); o diff da VM-0 vai depois do VM-0-D1.

## 5. Armadilhas desta tarefa
- Não tocar na frente de UI (`ui/temas-v1`, `src/yuzu/`, `docs/desenho-tecnico-ui-temas.md`, `docs/plano-ui-temas.md`,
  `tools/qt-library-harness/`).
- Preservar CRLF em `src/video_core/texture_cache/texture_cache.h`.
- Não ligar `EDEN_TEXTURE_TABLE_STATS=1` em medidas de `render_thread=on` (aciona `LendReason::Diagnostic`).
- O perfil `095547` está arquivado como `base-pin-keep`, mas rodou com `uniform_stream_reuse=off`.
- `diag_skip` zera as queries e corta ~27% dos draws: é teto, não previsão. Combo com `gpu_written_lists=off` piora.
- As referências (`xFritchx` `fritchii-v6`, `xLichx` `nx2`) pedem `add_repo` e um clone raso por sessão.
