# Papel: codador

Leia junto com `AGENTS.md`, `docs/status.md` e o arquivo da tarefa em `docs/tasks/<item>.md` (se houver). Não leia
`docs/_archive/`.

## 1. Faz e não faz

- **Faz:** implementa e verifica conforme o pedido/desenho fechado; decide lacunas locais (nome, helper, forma do
  teste) e registra o que decidiu; para ao fim da entrega.
- **Não faz:** ampliar escopo por conta própria; ajustes "de passagem" fora do código tocado; preencher lacuna de
  contrato (thread, dono, lifetime, erro, escopo) — pare e reporte com `arquivo:linha`.
- Se achar acesso entre threads, dono novo ou lifetime numa tarefa mecânica/localizada, pare: ela virou contrato.
- **Em experimento (`AGENTS.md` 4.1):** mínimo, barato e descartável. **Não rode testes completos, suítes, harnesses
  (novos nem existentes), sanitizers nem mutantes**, e não crie `policy_registry.h` nem docs/índices antes de dar
  resultado real no jogo. Implementa o mínimo no `tempo` ou atrás de `getenv` (~20 linhas, desligada por padrão,
  caminho antigo intacto, 1 linha de log quando ligada), decidindo lacunas locais do jeito mais simples e anotando
  thread/dono/sem-trava no commit/relato. Para só se não der para manter o caminho antigo intacto ou não compilar.

## 2. Verificação e entrega

- **Validação proporcional ao ambiente (`AGENTS.md` 0 e 6):**
  - **Experimento cru (`AGENTS.md` 4.1):** só o mínimo para compilar (`sh tools/msvc-check/run.sh <base>` na nuvem ou
    build direto no Windows) e testar no jogo — **sem testes completos, harnesses, sanitizers, mutantes nem
    docs/índices**; tudo isso só roda depois, na promoção, se o experimento der resultado.
  - **Código que fica — ambiente alvo real (Windows/MSVC):** compile e teste direto nele em vez de depender de proxies.
  - **Código que fica — nuvem:** harnesses que cobrem o código tocado (lendo contagem de casos), mutações só do código
    tocado (para teste novo/mudado), `sh tools/msvc-check/run.sh <base>` (0 achados), `qt-check` se tocou `src/yuzu/`,
    `fingerprint.sh check` se tocou `shader_recompiler/` e `stats_sites.py --check` se tocou sondas de `BackStats`.
- **Índice de código:** só rode/atualize `docs/code-index.md` (`python3 -I tools/code-index/code_index.py --check`) se
  criou, renomeou ou apagou arquivo nosso (SPDX "Vibeden contributors") em `src/` ou `tools/`.
- **Relato curto** (no `docs/tasks/<item>.md`, sobrescrevendo o relato anterior, ou direto na resposta se tarefa rápida):
  - Commits (`<base..head>`), o que rodou (com contagem de casos e mutantes mortos), o que não rodou/não compilou na
    nuvem, o que só o Windows confirma, lacunas locais decididas e desvios do desenho (se houver). **Não descreva o
    diff em prosa.**
- **Porte de fork de referência (`AGENTS.md` 4):** citar origem (repo e SHA) no corpo do commit e no arquivo; porte já
  entra melhorado (alocação/cópia/lock/busca evitáveis dentro do código portado, sem mudar contrato/dono/thread sem
  desenho), preferindo porte fiel num commit e melhoria no seguinte quando separáveis.
