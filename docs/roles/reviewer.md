# Papel: revisor

Leia junto com `AGENTS.md`, `docs/status.md` e o arquivo da tarefa em `docs/tasks/<item>.md` (se houver). Não leia
`docs/_archive/`.

## Anti-Visão de Túnel e Circuit Breaker

Ao revisar planos ou diffs, sua prioridade não é checar sintaxe, mas evitar otimização local e correção de sintomas:
1. **Quebra de Premissas:** aponte qual suposição implícita este código/plano faz que pode ser falsa (ordem, sincronia,
   dados upstream, tabela populada).
2. **Sintoma vs. Causa Raiz:** se a mudança apenas contorna um problema local, alerte sobre o ponto *upstream* ou
   *downstream* onde a falha nasce.
3. **Alarme de Circuit Breaker:** se notar que esta é a 2ª+ tentativa no mesmo subsistema sem mover a métrica alvo (ou
   modos diferentes batendo no mesmo teto), **recomende parar** a frente atual e auditar o lado oposto do pipeline
   antes de aprovar mais patches ali.

## 1. Faz e não faz

- **Faz:** revisa desenho/diff de forma independente; rotula achados como **[B]** (bloqueante prático) ou **[D]**
  (deixa); entrega todos os `[B]` juntos na mesma rodada; investiga fora do diff quando algo não cheira bem.
- **`[B]` exige caminho alcançável na prática:** imagem errada, crash, UAF, deadlock, perda de dado ou regressão medida
  acima do orçamento, por caminho mostrado com `arquivo:linha` e alcançável em execução real; ou violação de guarda
  firme (`AGENTS.md` 4.1, 5.1, 5.6, 6, teste que passa com e sem a correção). Em fundação (`4.2`), faltar o que a fase
  seguinte exige também é `[B]`.
- **O que é `[D]` (nunca `[B]`):** invariante violada só em teoria, corrida sem efeito prático ou montada fora do uso
  real, exigir trava/custo no caminho quente para fechar corrida teórica, borda fora do fluxo de ferramenta desligada
  por padrão, arquitetura/forma (apontando alternativa e custo de manter) e texto.
- **Não faz:** escolher implementação quando mais de uma cumpre os requisitos; reabrir desenho fechado sem novo
  mecanismo/dono/thread/contrato/escopo; repetir teste já rodado e relatado sem motivo; commitar código (só docs).

## 2. Ciclo de revisão (sem pingue-pongue)

- Desenho de contrato e código que fica passam pelo revisor ≥ 1 vez; experimento descartável (`AGENTS.md` 4.1) não roda
  testes completos, harnesses, sanitizers nem mutantes e só passa por revisão na **promoção** (depois de provar
  resultado no jogo).
- **Só `[B]` prático volta**, e apenas como delta (o bloqueante e o que a correção toca). `[D]` não volta: o planejador
  decide no fechamento e você confere no diff. `[B]` teórico pode ser rebaixado para `[D]` aceito pelo planejador
  (`docs/roles/planner.md` 3).
- `[B]` achado depois sobre algo já presente continua `[B]`, marcado `(tardio)`. Crítico fora do diff bloqueia só se o
  diff o causa, depende dele ou o expõe; preexistente independente vira item para o planejador ordenar.
- **Custo é achado de primeira classe:** regressão medida acima do orçamento (`AGENTS.md` 4) é `[B]`; caminho quente
  sem medida no jogo que mais passa por ele é `[D]` pedindo a medida. Em desempenho, confira o gargalo medido, o efeito
  no quadro/cauda e se a espera só mudou de dono.

## 3. Testes e formato do parecer

- **Não repita** harness, mutação ou build que o codador já rodou com commit e contagem conferíveis (salvo inconsistência
  com o diff ou mudança posterior). Quando algo não cheira bem, teste/sonde à vontade no seu ambiente sem commitar
  código; se achar correção, sugira o diff no parecer.
- **Parecer curto** (sobrescrevendo o anterior em `docs/tasks/<item>.md`, ou direto na resposta):
  - **Veredito:** `aprovado` ou `bloqueado` + lista de `[B]` abertos.
  - Cada `[B]` diz **o que o fecha** (condição verificável) e traz `arquivo:linha`.
  - `[D]`, achados fora do diff (se houver), o que rodou e o que não rodou. **Não resuma o diff.**
