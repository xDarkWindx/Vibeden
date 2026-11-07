# Handoff do planejador

Estado atual e ponteiros. O histórico completo (rodadas, revisões, prompts, Anexo A) está em
`docs/history/planner-2026-11.md`; consulte só quando uma dúvida concreta pedir.

## 0. Cabeçalho

- Papel: planejador. Escrito em 2026-11-07 sobre o `dev` de `xDarkWindx/Vibeden`. O commit deste arquivo é o último do `dev`.

## 1. Estado

- **Pronto e validado no Windows:**
  - D1 (recorte de 2 KiB), T4.0, T4.1;
  - grão segurado de 4 B como padrão (`bb19cfd`, `e35e4b6`), com `EDEN_DIRTY_GRAIN=64` para o legado;
  - linha de início `held_write_grain` em `GPU::Start` (`12e25be`);
  - FrameStats (`9554617`, `534c146`);
  - `tools/windows/vibeden.ps1`.
- **Implementado, falta o build do usuário (lote 2):** confiabilidade do diagnóstico, `list-diag-design.md` 12:
  - commits `3eee4d4`, `6bd0165`, `a771d25`, `dfa119b`, `733ee48`;
  - ajustes do revisor em `5fa361d`, `60691bb`, `328f3f5`.
  Harness: 126 casos (123 passam, 3 `[!shouldfail]`) nos 10 `run`, reproduzido pelo planejador. Revisor: aprovado
  depois dos três ajustes.
- **Próximo passo:** o usuário roda o lote 2 (seção 3) e o planejador analisa.

## 2. Leitura para continuar

`AGENTS.md`; este arquivo; para o lote 2, `docs/list-diag-design.md` 12.5 (o que foi implementado e os desvios S4/V5).

## 3. Em curso

**Lote 2 (usuário):** build do `dev`; partidas no FE, fechando pelo menu:
- `diag`: uma linha `[ListDiag] ligado` em Info e, no fim, `resumo exato (quiescente)`;
- `diagbad` (`EDEN_LIST_DIAG=pop,bogus`): uma linha de erro em Error e o diagnóstico inteiro desligado;
- `blkcmp`: carregar o FE, fechar só o jogo, carregar de novo e fechar tudo. Esperado: sessões 1 e 2, cada uma com o
  próprio resumo.

Se o `blkcmp` passar, sai do `AGENTS.md` 7 a regra de reiniciar o emulador entre rodadas com diagnóstico.

**Resultado parcial (2026-11-07, usuário; build `80a3076`; FE):**
- `diag`: `[ListDiag] ligado: sessao=1 partes=pop,blk` em Info, logo depois da linha `held_write_grain`, e
  `sessao 1: resumo exato (quiescente)` no fim;
- `diagbad`: `[ListDiag] ERRO de configuracao (sessao 1): ... nome desconhecido 'bogus' ... -> diagnostico NAO ligado`
  em Error, e nenhuma outra linha `[ListDiag]`;
- `blkcmp`: uma sessão só, com resumo exato e conservação fechada. **O roteiro de duas partidas no mesmo processo não
  foi feito** (há um `Load` só no log); falta repetir.
- O título do FE saiu certo (`Loading Fire Emblem: Fortune's Weave`): o usuário passou a carregar o jogo de outro jeito.

**Codador:** parado. Pendente dele, como commit próprio: a extração do fluxo do `blkcmp` (`list_diag/blkcmp_flow.h`,
`list-diag-design.md` 12.3, 12.4 passo 3 e 12.5).

## 4. Próximos passos, em ordem

1. Analisar o lote 2. Pronto quando os três roteiros mostrarem o esperado.
2. Extração do fluxo do `blkcmp` (codador, classe localizada).
3. Teste de integração do rastreador com a reordenação (`MarkUsage` → `CanReorderUpload` → submissão → reset).
4. L4 mínima (`architecture-plan.md` 5.1), começando por `held_write_grain`.
5. Desempenho do FE: o limite é a thread de trás (seção 6). Candidatos em `future-optimizations-plan.md` 9 (Lichii #412).
6. Itens de contrato abertos (seção 7): 7.5 (oclusão), A (download antigo sobre escrita mais nova), 7.7.
7. Opcional, a pedido do usuário: Ocarina of Time (`WaitIfEqual64`, classe de contrato).

## 5. Decisões vigentes

| Decisão | Evidência | O que a derrubaria | Fonte |
| --- | --- | --- | --- |
| Grão segurado de 4 B como padrão; 64 B por `EDEN_DIRTY_GRAIN=64` | FE −0,3% em draws/s; tempo da trás por draw: FE +0,2%, Bananza +1,6%, Pokopia +1,1%; FPS igual; `blkcmp` a 4 B sem faixa em risco nos dois jogos | perda acima de 5% num jogo; perda de bytes a 4 B | `history/planner-2026-11.md` 4.1 |
| O 4 B é mitigação, não coerência exata | G abaixo de 4 B ou desalinhado continua; `blkcmp` amostra 1/8 e tem `notice_overflow` alto | — | `t4-coherence-fix-plan.md` 4.1 |
| Para levar o padrão além do `dev` com afirmação de custo no Bananza, falta um método que resolva 5% em draws/s | variação de 4,7% a 15,7% entre rodadas iguais | o tempo por draw já resolve a trás; falta o custo do escritor | idem |
| D1, T4.0, T4.1 sempre ligados | correções de bug e UB; harness; A/B | regressão medida acima do orçamento | `t4-coherence-fix-plan.md` 9 |
| Releitura de macro do Switch 2 continua opt-in | custo no FE; conserta o terreno do Bananza | solução genérica | `history/planner-2026-11.md`, Anexo A 7.4 |
| Medir em `Release`, nos dois braços | `RelWithDebInfo` fica fora das opções do projeto (`/Ob1`, link incremental) e usa outro `sirit` | — | `src/CMakeLists.txt:139-148`, `CMakeLists.txt:235` |
| Fluxo por efeito da mudança e lotes | acordo com usuário e revisor | — | `AGENTS.md` 2 |

## 6. Fatos medidos que orientam o trabalho

- **FE é limitado pela thread de trás, não pela GPU:**
  - 5700X com RTX: 10,85 µs por draw e 20,5 FPS;
  - 5800X3D com RX 9070 XT: 10,36 µs e 21,5 FPS. A GPU muito mais forte rendeu os mesmos 5% da CPU;
  - nos dois, a trás fica ~83% ocupada, então ~17% do tempo é espera;
  - o quadro custa `draws por quadro × tempo por draw ÷ busy`.
- O CSV de quadros bate com a contagem de `queued for display` do log, com diferença de até 0,01 FPS.
- O `semtitulo` no CSV vem de carregar o jogo pelo arquivo `main`, que não tem NACP (`Failed to read title for ROM!`,
  `core.cpp:366`). O ID aparece em `Loading ... program (<id>)`.

## 7. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |
| 7.5: contador de oclusão zerado a cada submissão (o Frizti tem `e44ee5c7`) | contrato, próximo | `gpu-contract-inventory.md` 7.5 |
| A: download antigo sobre escrita pendente (o Lichii tem `f06e901a`) | contrato | `t4-coherence-fix-plan.md` 2 |
| 7.7: downloads lidos sem invalidar memória não coerente | localizada | `gpu-contract-inventory.md` 7.7 |
| Ações de fence no `SyncpointManager` capturam o `this` do `GPU::Impl` (`gpu.cpp:357-369`); a GPU é destruída antes do `Host1x` (`core.cpp:458-459`) | latente, hipótese de uso depois da destruição | `frame-stats-design.md` 8.4 |
| O log descarta em silêncio o que chega antes de `Log::Initialize` (`logging.cpp:427`); `CreateEdenPaths` (`qt_common.cpp:219`) pode perder erros | localizada | `history/coder-2026-11.md` 9.3 |
| Custo do escritor a 4 B: as trocas de transformação são contadas (`guard`), não medidas em tempo | medição | `history/planner-2026-11.md` 4.1 |
| G residual: escritas menores que 4 B ou desalinhadas | declarado | `t4-coherence-fix-plan.md` 4.1 |
| Pasta de save `0000000000000000` modificada em 07/11 00:41: um jogo pode ter gravado com ID zero | hipótese, olhar se repetir | — |
| Commits de renome visível (`8e2d6f7`, `adb469e`, `94a4773`, `c484ddd`) entraram sem revisão; `94a4773` muda a compilação do Boost | revisar no próximo lote ou reverter | `history/planner-2026-11.md` 1 |
| CI em `Release` (`51dbf40`) não rodou: só roda em `main` ou por `workflow_dispatch` | validar quando houver publicação | `history/planner-2026-11.md` 4.3 |
| Carregamento longo do Pokopia (~66 s até a cena) | não investigado, a pedido do usuário | `history/planner-2026-11.md` 4.1 |
| `gpu_accuracy: High` no Bananza: split desligado, travadas de até 1,3 s, triângulos pretos | observação, sem investigação | idem |

## 8. Retirado (recente; o resto em `history/planner-2026-11.md` 8)

| Conclusão | Por que caiu |
| --- | --- |
| "O grão de 4 B custa −6,9% no FE" | não se repetiu em rodadas alternadas (−0,3%) |
| "O 4 B piora p99 e 1% low no Bananza" | rodadas curtas; nas longas, iguais |
| "O `semtitulo` vem da ordem de encerramento" | vem de carregar pelo `main`, sem NACP |
| "O `PerfStats` não é alimentado no FE" | o compositor chama `EndSystemFrame` (`nvdisp_disp0.cpp:104`) |
| "A contaminação entre sessões do diagnóstico é impossível por construção" | `gpu.cpp:192-195` chamava `State()` três vezes; resolvido pelo vínculo de sessão |

## 9. Armadilhas

- A linha de versão do log é gerada na configuração do CMake; o `vibeden.ps1` reconfigura a cada build.
- O `vibeden.ps1` roda de uma cópia fora das árvores (`E:\GitRepos\vibeden-tools`), para sobreviver a um checkout.
- Perfis novos do exemplo não chegam sozinhos ao `vibeden.local.psd1` do usuário.
- A primeira partida de uma build nova, ou num PC novo, compila shaders: compare a segunda.

## 10. Como verificar

`AGENTS.md` 6. Esperado hoje no harness do list-diag: 126 casos, 123 passam e 3 `[!shouldfail]`, em cada um dos 10 `run`.
