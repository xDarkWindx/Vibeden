# Handoff: revisor

Atualizado: 2026-11-14 · `dev` no commit deste parecer, sobre `85b12b8` · `main` em `85beb24` (marco de 2026-11-14)

## 1. Agora
- Em curso: nenhum; item 34 atendido.
- Próximo passo: fechar os contratos do consumidor de command lists GPU · quem: planejador · pronto quando: CL-B1 a B4 atendidos em 15.7.
- Depois, em ordem: revisão só do delta dos bloqueantes e do que o fechamento novo tocar, antes do codador.
- Bloqueio: CL-B1 a B4 no desenho, sem implementação autorizada por este parecer.

## 2. Leia antes de agir
- `gpu-produced-data-plan.md` 15.7: parecer completo e critérios de fechamento; 4.2/11 são os contratos e casos existentes.
- `architecture-plan.md` 2.2: validade de transferência e progresso dos canais.
- `code-index.md`: modelo de contratos, captura de comandos e staging reutilizáveis.

## 3. Aguardando validação
nenhum (fonte do lote Windows: `windows-pending.md`).

## 4. Passagens em aberto
- Para planejador: CL-B1 a B4, CL-D1/D2 · este parecer sobre `85b12b8` · espera: fechamento e delta.

## 5. Decisões vigentes
- Revisor commita só documentos; nenhum teste novo executado para desenho sem implementação.
- Cópias podem ser caminho rápido se preservarem ordem, versão, progresso e visibilidade; a primeira leitura antiga de comando não é mitigação permitida.

## 6. Aberto
`backlog.md`; 7.9-B6, 7.5-B11 e VIC-B1 a B8 independentes continuam; Windows em `windows-pending.md`.
## 7. Retirado
nenhum.
## 8. Armadilhas desta tarefa
- Bit 0 antes de o produtor ser processado não prova ausência de escrita; tick livre não implica cache CPU invalidado.
- Dreno não recupera palavras da submissão já reaproveitadas pela CPU; referência não substitui prova do contrato local.
