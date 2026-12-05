# Tarefas abertas (`docs/tasks/`)

Pasta de passagem descartável entre sessões de agentes.

- Crie `<item>.md` **apenas** para tarefa entre sessões que precise de desenho curto, relato ou parecer. Tarefa rápida
  ou subagente na mesma sessão vai direto no prompt.
- **Sobrescreva no lugar** o que mudou (estado, desenho fechado, relato, `[B]`/`[D]` abertos); não empilhe rodadas.
- **Fechou → `git rm docs/tasks/<item>.md`.** Se mudou a arquitetura de forma permanente, atualize o trecho
  correspondente em `docs/architecture.md`.
