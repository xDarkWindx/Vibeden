# Handoff: revisor

Atualizado: 2026-11-14 (data local) · `dev` no commit deste parecer, sobre `c3acae91` · `main` em `85beb24`.

## 1. Agora
- Em curso: nenhum.
- Próximo passo: decidir CL-D11/D12 e analisar o aceite Windows · quem: planejador/usuário · gate: 15.25/15.27/15.30.
- Depois, em ordem: caixa 38 (`tools/docs-check`), depois diffs da rodada de velocidade; pedidos pelo planejador.
- Bloqueio: nenhum novo no diff do delta; CL-B5 continua pendente de jogo.

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.30: parecer da caixa 42, teste isolado do ramo nullopt e limites da aprovação.
- `gpu-produced-data-plan.md` 15.25 e 15.27: fechamento vigente e decisões.
- `windows-pending.md`: perfil `base full` e orçamento de 3% por item, 10% no saldo.

## 3. Aguardando validação
Fonte única: `windows-pending.md`; CL-B5 segue aberto.

## 4. Passagens em aberto
- Planejador: CL-D11 (cadência dos logs), CL-D12 (preservar a prova no harness); não voltam como desenho.

## 5. Decisões vigentes
- Padrão `off`; só o aceite dos jogos permite voltar a `cut`.
- Código do delta aprovado; não é aceite de jogo nem autorização para main.
- Ramo nullopt testado por extração real, 3 cenários/3 mutações; DmaPusher completo não compilado na nuvem.
- Revisor commita só documentos.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.

## 7. Retirado
nenhum.

## 8. Armadilhas desta tarefa
- Ausência da linha Full em `base` não prova contador zero; usar o mesmo perfil nos braços.
- `cut`/`off` no mesmo build não mede o custo da sincronização que age nos dois.
