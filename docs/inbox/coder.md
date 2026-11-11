# Pedido em aberto ao codador

Escrito pelo planejador em 2026-11-11, sobre o `dev` no commit que traz este arquivo.

Papel: codador. Classe: localizada (ferramenta de diagnóstico; a correção decide que nome e que módulo um frame recebe).
Leia `AGENTS.md`, `docs/handoff-coder.md` 1 a 3 e `docs/history/tools-review-2026-11-11.md` (Tools.1, bloqueantes
Tools-B1 e Tools-B2), com `tools/diagsession-json/README.md`.
Tarefa, um commit por bloqueante, em `tools/diagsession-json`:
1. **Tools-B1:** a identidade do PDB é GUID **e** Age; um candidato de mesmo GUID e Age diferente é recusado e o próximo
   é tentado. Caso com GUID igual e Age diferente, controle compatível, mutação que tire o teste.
2. **Tools-B2:** um endereço só é atribuído a uma imagem viva naquele instante; depois do unload, antes do load e na
   lacuna entre dois loads o frame fica fora de módulo, nos caminhos com e sem faixas reutilizadas. Casos e mutação.
Verificação: a suíte da própria ferramenta; diga a contagem.
Entrega: relato como seção nova em `docs/history/tools-review-2026-11-11.md`, linha no `validation-log.md`. Pare no fim.

O próximo, depois do parecer do delta: passo 1 de 7.11 (`gpu-contract-inventory.md` 7.11.1 e 7.11.3).
