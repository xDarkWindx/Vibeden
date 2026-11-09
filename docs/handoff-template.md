# Modelo de handoff (troca de contexto)

Copie este modelo para `docs/handoff-<papel>.md` (por exemplo `handoff-planner.md`, `handoff-coder.md`) ou para o doc
de uma tarefa. Um handoff é o **estado** e os **ponteiros** (registros de rodadas e revisões vão para `docs/history/` ou para o plano do item): quem chega lê `AGENTS.md`, depois este arquivo, depois só o
que ele mandar ler. Não repita o conteúdo de outros docs; aponte para a seção. O estado de cada item fica no quadro do topo do doc
do item; o handoff aponta para ele. Toda afirmação diz o grau (verificado,
medido ou hipótese) e o commit em que vale.

Atualize-o **antes** de parar: no fim de uma tarefa, quando o contexto estiver perto do limite, ou quando o papel ou o
assunto mudar. O que está desatualizado é pior que o que não existe: marque como **retirado**, com o motivo, em vez de
apagar. Item encerrado sai do handoff no mesmo commit que o encerra (o registro fica no doc do item ou em
`docs/history/`).

---

## 0. Cabeçalho

- **Papel:** planejador / revisor / codador / outro
- **Escrito em:** AAAA-MM-DD, sobre o commit `<sha>` do branch `<branch>` de `<repo>`
- **Para quem:** quem continua (nova conversa do mesmo papel, outro papel, o usuário)

## 1. Estado em três linhas

O que está pronto, o que está em curso e o próximo passo. Se alguém só ler isto, não deve errar o próximo passo.

## 2. Leia antes de agir

Lista curta e em ordem: `AGENTS.md`, este arquivo, e as seções exatas (`doc.md` seção X) necessárias para o próximo
passo. Nada além do necessário.

## 3. Pronto, esperando validação

Só ponteiros: item, o que a validação precisa mostrar, seção do relato. Nada de lista de commits feitos nem de contagens (o
handoff não é diário, `AGENTS.md` 10): o relato fica no doc do item e a linha do que rodou em `history/validation-log.md`.
No handoff do planejador esta seção é o lote Windows, e é o único lugar dessas pendências.

| Item | O que mostrar | Onde está o relato |
| --- | --- | --- |
| nome | harness, jogo ou A/B que falta | `doc.md` seção X |

## 4. Em curso

O que foi pedido a quem (codador, revisor, usuário), em que estado está e o que se espera de volta. Inclua o prompt
mandado, ou aponte para ele.

## 5. Próximos passos, em ordem

1. Passo, quem faz, critério de pronto.
2. ...

## 6. Decisões tomadas

| Decisão | Evidência | O que a derrubaria | Onde está registrada |
| --- | --- | --- | --- |

## 7. Aberto

Defeitos conhecidos, pendências e perguntas ao usuário, cada um com dono e prioridade. Diga o que **não** está
resolvido, para ninguém declarar como resolvido.

## 8. Retirado

Conclusões que caíram, com o motivo e onde estavam. Não apagar.

## 9. Armadilhas desta tarefa

Só as desta tarefa; as gerais ficam em `AGENTS.md` 11 e não se repetem aqui. O que já fez alguém errar aqui (comando, arquivo com CRLF, chave temporária ativa, log que engana).

## 10. Como verificar

Os comandos exatos para reproduzir o estado: harness, mutantes, benchmark, e o que só o build do usuário confirma.

Seção sem conteúdo pode ser omitida; a numeração das que ficam pode ser corrida (os três handoffs atuais fazem isso).
