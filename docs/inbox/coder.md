# Pedido em aberto ao codador

**Um pedido (planejador, 2026-11-15).** O histórico é o git.

```text
Papel: codador. Traga a ponta do `dev` (este arquivo está nela; o seu ajuste já está integrado, com o prefixo `[EMULATOR CODE]` nas mensagens).
Item: delta do ajuste das command lists: a escrita da CPU sobre região sem buffer (ramo `!is_dirty` de `BufferCache::OnCPUWrite`) também retira.
Classe: contrato (é o ramo não segurado de 15.36(a)); decisão em `docs/gpu-produced-data-plan.md` 15.40.
Fazer: `NoteCpuWriteApplied` antes do `return false` desse ramo; um caso em `cache_hooks.cpp` (página de lista com proveniência, região não registrada, escrita da CPU depois da submissão: consome a cópia) e a mutação em `hooks_mutants.py`.
Lembrete: mensagem de commit que toca `src/` começa com `[EMULATOR CODE] ` (`AGENTS.md` 3).
Onde trabalhar: branch criado do `dev`. Resposta: acréscimo curto ao relato 15.39 (o que mudou e a contagem), a linha no `validation-log.md` e o `msvc-check`.
```
