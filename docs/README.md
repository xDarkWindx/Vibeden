# Documentação do Vibeden

Conjunto enxuto de documentos vivos. **Não crie novos docs sem necessidade** e **não leia `docs/_archive/`** (arquivo
histórico proibido aos agentes, salvo pedido explícito do usuário).

## Documentos vivos

| Arquivo | Para quê |
| --- | --- |
| [AGENTS.md](../AGENTS.md) | regras globais do projeto, pensamento crítico e guardas firmes |
| `roles/` (`planner.md`, `coder.md`, `reviewer.md`, `auditor.md`, `tester.md`) | fluxo curto de cada papel |
| `architecture.md` | princípios de arquitetura e desenho atual real do emulador |
| `tools.md` | guia único de build/teste (Windows e nuvem), medição, servidor de depuração e chaves `EDEN_*` |
| `status.md` | painel vivo: fila atual, pendências de Windows, âncoras dos 4 jogos e becos sem saída (com teto) |
| `tasks/` | um arquivo descartável por tarefa ativa entre sessões (`git rm` ao encerrar) |
| `code-index.md` | índice de arquivos nossos em `src/` e `tools/` (`tools/code-index/code_index.py --check`) |
| `logs/` (`INDEX.md`) | índice gerado das partidas guardadas em `docs/logs/` (`tools/logs-index/logs_index.py --check`) |

## Dados usados por ferramentas/testes (não mover nem apagar)

- `docs/dumps/` — corpus de shaders nativos (`shaders.zip`, `translation.fingerprint`) usado pelo `fingerprint.sh`.
- `docs/logs/` — logs/CSVs de referência e `INDEX.md`.
- `docs/reference/host-*/` — fatos Vulkan da RTX 5060 Ti e RX 9070 XT lidos pelos testes de shader.
- `docs/config/theme-v1.schema.json` — schema JSON dos temas Qt lido pelo `theme-manifest-harness`.
- `docs/user/` e docs herdados do Eden na raiz de `docs/` — mantidos intactos do upstream (não mantidos aqui).
