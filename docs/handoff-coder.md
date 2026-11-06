# Handoff do codador

Formato: `docs/handoff-template.md`. Leia primeiro o `AGENTS.md`. O handoff antigo do codador, com o histórico do T1 ao
T3, é o `docs/handoff-contracts-prototype.md`; consulte-o só quando um prompt pedir.

## 0. Cabeçalho

- **Papel:** codador.
- **Escrito em:** 2026-11-06, sobre o branch `dev` de `xDarkWindx/Vibeden`.
- **Para quem:** a próxima sessão do codador.

## 1. Estado em três linhas

- **Última entrega:** `e58b9ff` (contador do `guard`) e `ad7cee4` (identidade `held_write_grain`), com o revisor.
- **Em curso:** nada. Espere o prompt do planejador.
- **Próximo passo provável:** o desenho da confiabilidade do diagnóstico (`docs/handoff-planner.md` 4 e 5).

## 2. Leia antes de agir

1. `AGENTS.md`, inteiro.
2. Este arquivo.
3. O prompt do planejador, e só as seções que ele cita.

## 3. Como trabalhar

- Comece com `git fetch origin dev` e traga o commit que o prompt indicar. Trabalhe no `dev` e faça push nele.
- **Uma tarefa por vez.** Faça só o que o prompt pede, sem ajustes "de passagem", e **pare** no fim, avisando com os hashes.
- Quando o prompt pedir "só o desenho", não escreva código.
- Antes de editar um arquivo, confira se ele usa CRLF e preserve.
- Instrumentação sempre atrás de `BackStats::Enabled()` ou equivalente. Diagnóstico desligado por padrão.
- Commits em inglês, explicando o porquê, com as linhas de atribuição da sessão e sem identificador de modelo.

## 4. O que toda resposta ao planejador traz

1. Os hashes, na ordem.
2. O que mudou, por item, e qualquer escolha que o prompt deixou em aberto, com o porquê.
3. Os resultados de `tools/list-diag-harness/run.sh` (os três builds e os dois grãos) e dos dois mutantes.
4. As mutações feitas para provar que os testes novos falham sem a correção, e quantos casos cada uma derrubou.
5. Os arquivos que não compilaram na nuvem (`core/memory.cpp`, `video_core/gpu.cpp`, templates do `buffer_cache.h`,
   `vk_*`, `back_thread_stats.cpp` real e o MSVC).
6. O que só o build do usuário confirma.

## 5. Armadilhas

- O harness precisa de `catch2`, `libboost-dev` e `libfmt-dev` no container.
- O `fmt` do container conflita com o `logging.h`: a checagem de sintaxe de `back_thread_stats.cpp` dá erros de versão
  antigos, que não são seus.
- Os casos `[!shouldfail]` documentam defeitos conhecidos: não os apague para deixar a suíte limpa.
- `pkill -f <padrão>` mata o próprio shell se o padrão estiver na linha de comando.
