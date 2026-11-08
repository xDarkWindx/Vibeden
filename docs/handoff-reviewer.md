# Handoff do revisor

Estado atual e ponteiros. O registro de cada revisão (evidências, sondagens, contagens) está em
`docs/history/reviewer-2026-11.md`; o handoff anterior, completo, na seção 12 dele.

## 0. Cabeçalho

- Papel: revisor. Atualizado em 2026-11-08 após revisão tripla sobre `eb36db3`; pareceres em `2335f0c`.

## 1. Estado

- **K1/O1: rascunho aceito sem [B], ainda precisa fechar.** Parecer `ocarina-plan.md` **O1.1**.
  **[D]** confirmar fonte/ABI de 32 bits antes de fechar; incluir fonte geradora e teste do wrapper real,
  preservar s32 nos tipos 0/1/2 e validar a leitura nova. O0.1 comprova o aborto segundo análise do planejador,
  não a SVC causadora; log avulso não reanalisado nesta revisão. K1 continua hipótese forte para o boot.
- **Diff A3/A4 `0bd820e`: ajustar, dois [B] juntos em `gpu-produced-data-plan.md` 13.18.**
  **B1:** teste de despacho com engines falsas vazias não entrega os casos exigidos de macros reais Maxwell/Kepler,
  término no lote, parâmetros entre entradas e span mutável entre consumidores. **B2:** depois da última checagem
  de prazo, Invalidate/Read pode ultrapassar o limite e publicar Ready; sem split Wait só ocorre depois do callback.
  Corrigir transição terminal vencida e acrescentar cobertura da receita. Retorno só desses deltas e do que tocarem.
  **[D]** A/B FE com cmd desligado contra `489357f`, cobertura/interferência Bananza separada, época no ledger,
  métricas de espera e limites de fakes/LSan. Sem aceite do diff ou liberação da 4.2 nesta rodada.
- **7.5: mecanismo do delta aceito para fechamento, sem [B] novo.** Parecer inventário **7.5.6**, escolhas 7.5.5
  sobre investigação 7.5.3. B1/B2 de 7.5.2 atendidos **no desenho** por segmentos/cursor/épocas, snapshots absolutos,
  redução serial, cap 256/8 com aposentadoria e caminho CPU especial completo. Falta desenho fechado consolidado e
  implementação/validação; reset da submissão continua defeito no código. **[D]** delimitação precisa da fence
  relaxada, dois condicionais nos drivers especiais, progresso CPU/GPU sem reports, barreiras/reuso e custo físico.
- **Verificação desta entrega:** somente leitura; suspeitas dos stubs de macros e callback após timeout motivaram
  aprofundar consumidores reais e terminal/lifetime/join. Não constatei UAF no caminho lido; não é prova Vulkan.
  Contagens do relato conferidas (18+10=28 casos, 29 mutantes), sem reproduzir. Nenhum build/harness/sonda/mutante/
  sanitizer/MSVC/jogo/A/B/consulta externa. Diff check limpo; linha append-only no validation-log. Evidências completas
  nos três pareceres, sem alterar produção, testes ou ferramentas. Pareceres prévios 13.12/7.5.2 preservados nos planos.

- **Deltas T1-B1/G3 aprovados, sem [B] novo:** `cae1b51`, `99cfb8e`, `b194d47`, relato `18849a3`.
  Parecer `test-suite-health.md` **T1.6**, `e574c9e`; fechamento **T1.4** (`21c1f7b`).
  **T1-B1 encerrado:** make/-MMD, remoção de restos e falha de compile propagada, runner constrói antes.
  **G3-B1/B2 encerrados:** descriptor local, mesmas transições, sem poda, teto de entradas com erro antes
  de criar/ler/liberar a requisição recusada; posse existente mantida. Os bloqueantes anteriores e o
  rascunho substituído permanecem em T1.3/T1.2, não são pendências atuais de código.
- **[D] de T1.6:** wrapper preliminar saía 1 em erro; correção posterior registrada como `02abcbc`
  no validation-log (não reavaliada nesta rodada, restrita a 7.5).
  Recusa de QMD encadeado não desfaz efeitos dos anteriores; teste/relato explicitam o escopo.
  32 MiB MSVC é estimativa, não limite de bytes comprovado; a sonda diferencial é só relatada.
  Ligação IR continua parcial; SIGSEGV/UDP seguem com os limites já registrados em T1.3.
- **Verificação:** O2 superficial do arquivo puro native_semaphore: **12 casos/8865 asserções**, sem
  avisos; quatro padrões únicos. Sonda isolada confirmou status 1 do wrapper quando o build retorna 2.
  Sem repetir IR completo, mutantes/sanitizers/diferencial; kepler_compute.cpp só lido.
  Na revisão T1.6 pendiam Windows/A/B; registros posteriores no validation-log apontam T1.8/T1.9:
  A/B FE alternado contra **21c1f7b**, 0 history limit; suíte 772 casos/769 passam/3 shouldfail,
  marco avançado pelo planejador. Esses logs/resultados não foram reanalisados nesta tarefa. UDP
  continua pendência separada. Parecer T1.6 preservado; não reabrir T1/G3 na investigação 7.5.

- **S1 [B1] encerrado:** `29f34a6` aprovado no delta, S1.4 conferido; parecer S1.5 (`dc97953`).
  Só S32 INC/DEC volta a ser rejeitado; U32 e F32 inalterados. Padrões accept-any-type/f32-any-operation
  mantêm o efeito; mutante novo cobre a restrição S32. O2 superficial [red-type]: 3 casos/61 asserções,
  passa. Mutantes/sanitizers não repetidos sem suspeita; relato 0/3 e seis kills conferido por leitura.
  Sem MSVC/jogo/A/B naquela revisão. Windows posterior registrado pelo planejador na subseção
  “S1.5 Validação no Windows” (9ca9341: MSVC 3/61, FE 200 s sem rejeição, limites visuais/shader
  declarados); zip não reanalisado nesta rodada. Suíte completa agora é T1; S2 legado permanece separado.
  Registro append-only em history/validation-log.md.

- **7.8 diagnóstico aprovado por leitura, sem [B]** (`16681b8`, `54dc270`, `ebbc726`): inventário 7.8.4,
  registro append-only em `history/validation-log.md`. Captura das fences por valor/span e log no ~Impl
  conferidos; encerramento normal une GPU e fecha serviços antes do reset. Windows 7.8.3 já registra build
  e zeros nas cenas, mas não exercitou warning/resumo de divergência; zip não reanalisado nesta revisão.
  **[D]** tokens/caminho não provam corrida: troca do split/handoff podem dar falso positivo.
  **[D]** RecordOwner também ocorre por draw: corrigir “fora do caminho de draw” e observar custo na próxima
  medição conjunta, sem rodada exclusiva nova. **[D]** runner staging preservado na extração para header_mutants:
  tabela/exercise conferidos por AST, classificador intacto. Não repetidos harnesses por ausência de suspeita
  concreta, conforme Quando testar; relato 51/4429 e mutações conferido por leitura. Sem sondagem executável.
  Docs posteriores aa9b2ad/501be05 preservados naquela revisão; S1 tem parecer posterior acima.

- **Diff 544c4fd..3d11fe6 revisto em rodada única:** inventário **7.7.7**, histórico 18.
  **B1 retirado como bloqueante** na contestação (7.7.9, `5fcd9bc`): `37ef65a` aceito quanto a B1,
  com lifetime síncrono condicionado ao ownership serial quando Composite roda na thread da GPU.
  Não achei janela TickFrame entre Finish e última leitura nessa condição. Os callbacks fora dela
  continuam [D] no item “Dono do Composite”, diagnóstico primeiro, conforme 7.7.8; risco preexistente,
  sem ampliação pelo descritor. Não é garantia global nem conserto do dono; B1 original preservado como retirado.
  **[B2] Encerrado** no delta `03a8162`/`d61c333` (7.7.10, `197f981`): classificador comum idêntico
  por AST ao da L4; throw puro recusado com saída 2. Controles 10/10; L4 baseline 0/40, 35/35 mutações,
  182 combinações e listas ordenadas idênticas ao histórico; staging controle 0/12, sete mutações por
  asserção (1,5,2,3,5,2,2 casos). GCC 14.2.0/Catch2 3.8.1 fixed42. Sem revisão do resto de 7.7 ou B1.
  **[D1] `3d11fe6`:** relato/contagens conferidos; restrição de lifetime resolvida documentalmente em 7.7.9. Demais pontos do descritor fiéis por leitura; sem reabrir mecanismo fora de AGENTS 2.
- **Execução independente:** FrameStats O2/TSan/ASan+UBSan, **45/4390** em cada; mutantes reais
  sete derrubados por asserção (1,5,2,3,5,2,2 casos), controle 0/12. Windows gates em 7.7.7 [D3]:
  build, linhas FE/Pokopia e A/B contra a625ee8^; [invalidate] Windows 9 casos (12 Linux, 3 mortes POSIX).
  Sem MSVC/jogo/A/B na nuvem. A2.1 mantém o aceite estático separado e não foi reaberta.
- **Rumo após L4 e ideias de CPU:** revisão de `architecture-plan.md` 5.2 concluída em `637f0d8`. Direção aceita
  com ajustes, sem liberar implementação da reescrita: A3/A4 juntos num consumidor real; pacote de draw na mesma
  thread antes de concorrência; A5 e servidor completo A6 opcionais. Evidências, critérios e ordem em 5.2.1–5.2.2.
  Só docs, código conferido por leitura, `git diff --check` limpo; sem harness, jogo, MSVC ou medição nova.
- **L4 onda 1:** produção, R1/R2 e C4388 aceitos (5.16/5.19). `7fc2d7f` calibra o protocolo corretamente;
  reproduzidos 10/10 controles, baseline 0/40, 35/35 mutações/182 derrubadas com listas idênticas, e harness
  6 × 38/304 + 15 processos + D2. Windows: perfis, A/B e MSVC concluídos pelo usuário (5.17).
- **R3 aprovado; marco L4 onda 1 vencido** (`l4-policy-design.md` 5.20; histórico 15). `2bd7419`:
  sucesso CLI 0; teste falho (42), seleção vazia (2) e cenário falho (3) saem 1. Log salvo,
  ambiente restaurado e menu chega à segunda iteração após falha, verificados em PowerShell 7.5.4 Linux
  com comandos de controle. 5.1 só lido; nenhum jogo/A/B repetido. Controle com script anterior falha
  na exigência de status 1. Usuário fará avanço do `main` e redução dos perfis; esta revisão só publica docs.
- **Desenho da L4** aprovado com ajustes (`fb3182f`, contrato em 5.14).
- **CI Linux:** `ce2bac0` aprovado no diff (histórico 10); falta ler a execução real (`12c3db1` acrescentou o xvfb).
- **Pareceres vigentes de itens fechados:** T4.3 `t4-coherence-fix-plan.md` 11.7 (desenho 11.5.11); T4.2 10.7 e 10.9
  (desenho 10.5.13); renome no histórico 1 (aceite: instalação nova e modo portátil; C1 não bloqueia).
- **Documentos do revisor em vigor:** `implementation-plan-audit.md` (A1–A7 e a tabela de critérios),
  `ocarina-lichii-adaptation-study.md`, `model-selection.md`.

## 2. Leitura para continuar

`AGENTS.md`; este handoff; `ocarina-plan.md` **O1/O0.1/O1.1** para fechar K1;
`gpu-produced-data-plan.md` **13.18**, fechamento **13.13/13.15**, relato/conferência **13.16/13.17** para o delta do diff;
`gpu-contract-inventory.md` **7.5.6**, escolhas **7.5.5** e mecanismo **7.5.3 itens 1–6** para consolidar o fechamento.
`history/validation-log.md` registra execuções e omissões. Demais itens: usar só os ponteiros do estado acima
quando voltarem a ser tarefa; não reler/reabrir os marcos encerrados por hábito.

## 3. Próximo passo

Planejador: fechar K1 após confirmar ABI/fonte verificável e tratar cada [D] de O1.1; consolidar o mecanismo
7.5.3/7.5.5 com os limites e [D] de 7.5.6. Não implementar pelo rascunho antigo nem declarar 7.5 corrigido.
Codador/planejador: tratar B1/B2 de 13.18; próxima revisão A3/A4 só o delta das correções e seus efeitos.
Windows: build e cobertura real continuam pendentes; A/B FE cmd desligado contra 489357f e Bananza opt-in
medem coisas distintas. Não pedir jogo/teste profundo só por rotina; não liberar a correção da 4.2.
Retorno de desenho antes de codar só pelos gatilhos de AGENTS 2; 7.5 não depende de encerrar A3/A4.

## 4. Decisões que valem para as próximas revisões

- Desde 2026-11-08 (`AGENTS.md` 2): desenho de contrato em rodada única, achados rotulados [B]/[D], todos os
  bloqueantes juntos; volta só o delta nos gatilhos; sem recomendação de modelo/esforço (`model-selection.md` retirado).

- R1/R2/R3 encerrados; marco L4 onda 1 vencido (5.20). Validações Windows concluídas em 5.17 e
  mantidas; limites de coerência e orçamento medido continuam declarados.
- `Composite`/scheduler: ownership aberto; H2a na mesma submissão continua hipótese. Qualquer mudança no dono do
  scheduler passa por esse item antes.
- Exigir receitas de emissão usadas na produção, oráculos independentes e autotestes das dependências; a gravação
  Vulkan real continua com limite de leitura e build declarado.
- Uma rodada por braço é triagem; aceite pede repetição alternada quando o resultado decide algo.
- O legado é referência diferencial, não prova de correção; capturas que mudam sincronização têm classe de contrato.
- `OnCPUWrite` também muda rastreio; bitmap não retira sozinho seu lock. Os 80% antigos de macro no ring incluem
  draws; não estimar ganho de HLE por esse total. Premissas retiradas registradas em `architecture-plan.md` 5.2.2.
