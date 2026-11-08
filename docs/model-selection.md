# Modelo e esforço para implementar um desenho revisado

**Retirado em 2026-11-08 por decisão do usuário:** a recomendação de modelo e esforço na revisão não estava
funcionando para ele. O revisor não recomenda mais e o planejador não leva indicação ao prompt (`AGENTS.md` 2). O
texto abaixo fica só como registro histórico.

Orientação do usuário em **2026-11-07**. Documento operacional autorizado a nomear modelos, como exceção
restrita à regra de atribuição de `AGENTS.md` 3. Não identifica a autoria de commits e não altera os papéis.

## 1. Base informada pelo usuário

O usuário utiliza **assinaturas do Codex e Claude Code**, não cobrança por tokens como critério principal.
Configuração que informou usar desde o começo:

| Papel | Modelo | Esforço |
| --- | --- | --- |
| Codador | Claude Sonnet 5.5 | medium |
| Planejador | Claude Opus 5.5 | high |
| Revisor | GPT-6.1 Sol | high |

É relato do usuário, não reconstrução medida por commit. Essa é a base para sugerir mudanças pontuais, não
uma decisão de elevar todas as tarefas. O usuário escolhe o modelo; nenhum agente troca configurações ou
chama outro modelo automaticamente por causa deste documento.
**Esclarecimento do usuário:** essa base também não é um piso de capacidade/preço. Quando a tarefa é simples,
sem decisões e verificável, recomendar o codador mais barato capaz, inclusive **Haiku ou Terra**. Para tarefa
crítica e complexa, recomendar modelo mais forte. O critério é adequação à tarefa, não preservar Sonnet por hábito.

## 2. Sugestão depois da revisão

Ao aprovar um desenho (inclusive com ajustes delimitados), o revisor inclui uma indicação curta no plano:

> **Implementação sugerida:** modelo + esforço, ou manter o padrão. **Motivo:** dificuldade que resta após
> a revisão. **Escalar se:** condição observável. **Alternativa:** opção para outra cota/plataforma, se útil.

O planejador copia a indicação no próximo prompt. A sugestão não exige aprovação adicional para continuar
o fluxo já autorizado, não é requisito para aceitar um diff correto e não muda classe, escopo ou testes.
Se o desenho continua aberto, resolver primeiro as decisões técnicas; um modelo maior não substitui isso.
Para tarefa simples sem desenho formal, fazer a mesma avaliação na especificação/prompt, sem inventar uma
rodada de desenho só para selecionar modelo. A recomendação pode reduzir modelo **e** esforço, não apenas elevar.

Avaliar principalmente:

- **Decisões restantes:** instruções e interfaces já fechadas ou semântica ainda a descobrir;
- **Risco de erro silencioso:** concorrência, ownership, lifetime, ABI, visibilidade/ordem, efeitos entre caches;
- **Força da verificação:** teste independente e executável, ou adaptador só lido que depende de MSVC/driver;
- **Amplitude:** dependências entre arquivos e camadas, em vez de apenas quantidade de linhas;
- **Custo total:** cota, tempo, contexto já preparado e retrabalho, incluindo novas passagens entre papéis.

| Situação depois da revisão | Ponto de partida sugerido | Quando escalar |
| --- | --- | --- |
| Mecânica, repetitiva, sem decisões e com verificação direta: renome, comentário, literal, edição prescrita | Priorizar Claude Haiku 5.5; considerar GPT-6.1 Terra ou outro menor disponível se oferecer melhor custo total na conta; esforço baixo quando configurável e suficiente | O trabalho deixa de ser mecânico, aparece ambiguidade ou a verificação não distingue resultado correto e incorreto |
| Implementação simples e bem especificada, com poucos efeitos e teste independente | Considerar GPT-6.1 Terra com esforço baixo/medium; Haiku se a mudança for determinística e estiver ao alcance; Sonnet medium se o contexto/risco justificar | Divergência inexplicada, falha que exija nova decisão técnica ou dificuldade de verificar o resultado |
| Contrato bem delimitado com várias garantias interdependentes, lifetime ou teste que pode mascarar falha | Sonnet 5.5 high; GPT-6.1 Sol high/Standard como alternativa de cota | Bloqueio técnico concreto ou inconsistência persistente entre desenho, código e oráculo |
| Implementação crítica e complexa, com alto risco residual ou decisões entre várias camadas | Considerar Opus 5.5 high ou Sol 6.1 high; aumentar capacidade/esforço por motivo explícito, não insistir no mais barato | Nova decisão de arquitetura volta ao planejador/revisor; mais capacidade não autoriza ampliar escopo |
| Investigação sem causa conhecida ou desenho que precisa mudar | Voltar ao planejamento/revisão; considerar Opus 5.5 high para a investigação | Não insistir só aumentando esforço diante de falta de evidência ou decisão de escopo |

Essa tabela é **heurística**, não resultado experimental no Vibeden. Nem toda mudança de contrato precisa
de high ou de um modelo grande: um conserto cujo raciocínio e testes já estão fechados pode caber num menor.
Haiku e Terra não são ordenados por uma economia fixa entre assinaturas: verificar disponibilidade, cota,
esforço necessário e risco de retrabalho. Não tratar o menor preço por token como menor custo por entrega.
Não atribuir R1–R3,
falhas de compilação ou revisões anteriores ao nível de esforço sem comparação controlada; high não garante
correção. Não pedir o mesmo trabalho a vários modelos só para ranqueá-los, nem criar subagentes por padrão.

Registrar modelo/esforço efetivamente usados apenas se informados/conhecidos; não supor que a sugestão foi
seguida. Para calibrar escolhas futuras, observar entregas e retrabalho com causas concretas, limitações do
ambiente e consumo/tempo quando disponíveis. Uma entrega isolada não mede a superioridade de um modelo.

## 3. Benchmarks guardados (consulta em 2026-11-07)

**Fonte independente:** [Vals, Terminal-Bench 4.0](https://www.vals.ai/benchmarks/terminal-bench-4), atualizado
em 2026-11-05. Mesmo agente `mini-swe-agent`; três execuções do conjunto, uma tentativa por tarefa em cada
execução. São tarefas variadas de terminal, não um teste específico de C++/Vulkan.

| Modelo | Resolução reportada | Custo médio por teste no experimento (API, USD) |
| --- | --- | --- |
| Claude Opus 5.5 | 65,15% | 12,04 |
| Claude Sonnet 5.5 | 64,14% | 10,75 |
| GPT-6 Astra | 59,60% | 9,58 |
| Claude Fable 5.1 | 58,08% | 17,18 |
| GPT-6.1 Sol | 55,05% | 1,72 |
| GPT-6.1 Terra | 49,49% | 2,16 |

Não converter esses dólares em tarefas da assinatura. Não tratar a diferença pequena entre Opus e Sonnet
como vencedor estatístico sem olhar os intervalos. Agente, esforço, limites e ferramentas fazem parte do
experimento; o resultado não prevê diretamente Codex/Claude Code no nosso repositório nem medium versus high.

**Outra tarefa/avaliação:** [Scale, SWE-Bench Pro V2, Full](https://labs.scale.com/leaderboard/swe_bench_pro_public_v2?tab=full),
consultado na mesma data, reporta GPT-6.1 Sol xhigh com mini-swe-agent em **96,11 ± 1,24** e Sonnet 5.5 xhigh
com mini-swe-agent em **95,79 ± 1,30**. Intervalos sobrepostos; não demonstram vantagem clara entre ambos.
Não misturar esses números com SWE-bench Verified, V1, subset interno ou o índice Hard. Os resultados em
xhigh não medem a configuração atual do usuário.

**Relatos dos fornecedores, com esse grau de evidência:**

- [OpenAI, GPT-6.1 Sol](https://openai.com/index/introducing-gpt-6-1-sol/) relata desempenho próximo do Astra
  em tarefas de engenharia DeepSWE, com menor custo. Isso ajuda a considerar Sol antes de Astra, sem ser
  comparação local nem prova de consumo da assinatura por tarefa.
- [Anthropic, custo e inteligência](https://platform.claude.com/docs/en/about-claude/models/optimizing-for-cost-and-intelligence)
  compara esforço/modelo em conjuntos próprios. Os resultados apoiam avaliar custo por tarefa concluída,
  não só preço por token; não são diretamente o leaderboard público nem nosso custo de cota.

**Síntese da pesquisa para este fluxo:** Sol high/Standard é alternativa de custo-benefício; Sonnet é opção
para implementar um desenho fechado no fluxo existente; Opus fica como possibilidade de investigação mais
difícil. A recomendação anterior de Sol high não foi uma medição de que ele supera Sonnet medium no T4.3.
Com o padrão explicitado pelo usuário, preservar o fluxo e elevar esforço só onde há motivo é também um
critério de custo-benefício, mas não dispensa **reduzir** para Haiku/Terra quando a tarefa permitir. A economia
provável deve incluir o custo real de mudar de ambiente/contexto, sem usá-lo como justificativa automática
para manter um modelo maior. Não existe ranking único que escolha o codador de todo item.

## 4. Assinaturas e atualização

- [Codex, uso e preços](https://learn.chatgpt.com/docs/pricing): o consumo depende da tarefa e do contexto.
  Na consulta, Fast consumia a franquia incluída **2,5×** e Ultrafast **8×** em relação a Standard, nos
  modelos/modos suportados. Preço de API e tabela de créditos não determinam sozinhos a franquia incluída.
  Recomendar Standard ao priorizar cota; confirmar o modelo/modo disponível na conta.
- [Claude Code, modelos e limites](https://support.claude.com/en/articles/14552983-models-usage-and-limits-in-claude-code)
  recomenda Sonnet para a maioria das implementações e Opus para problemas mais difíceis, com maior consumo
  de cota. [Limites do Claude](https://support.claude.com/en/articles/11647753-how-do-usage-and-length-limits-work)
  são compartilhados entre as interfaces do produto e dependem também do esforço/contexto.
- Modelos, esforço, preços e franquias mudam. Os números da seção 3 são **snapshot datado**; consultar fontes
  primárias novamente antes de usá-los como retrato atual ou propor assinatura/troca com custo relevante.
  Não atualizar a pesquisa a cada revisão sem necessidade. Não estimar quantas entregas cabem no plano sem
  dados reais da conta. Compartilhar trabalho entre plataformas pode aliviar uma cota e consumir outra.

O ponto de aceite continua sendo código correto no contrato, testes sensíveis e validação aplicável.
Nome do modelo, esforço ou resultado de benchmark não substituem nenhuma dessas verificações.

## 5. Experiência local (relatos do usuário, um caso por linha)

Casos isolados, não ranking: servem para a próxima sugestão pesar a dificuldade real de uma tarefa, sem virar regra.

| Data | Tarefa | Modelo | O que aconteceu |
| --- | --- | --- | --- |
| 2026-11-07 | Lote 3 (7.7.1 e A2.1, duas entregas localizadas num prompt) | Terra | não seguiu a tarefa; a sessão registrada (`2c278f9`) parou sem código, depois de o harness não achar o Catch2 |
| 2026-11-07 | o mesmo lote | Sol 6.1 | instalou as dependências e seguiu as duas entregas; resultado pendente da revisão |

Leitura do planejador: um lote com dois itens, pontos de leitura espalhados por templates que não compilam na nuvem e um
teste que precisa de extração não é "tarefa simples e verificável" no sentido da seção 1; a sugestão de modelo barato
deve olhar também o ambiente (dependências ausentes, código que não compila na nuvem).
