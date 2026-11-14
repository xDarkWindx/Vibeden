# Modelos de handoff e de passagem

Leia só o modelo que vai preencher. Cada modelo é um bloco para copiar; `<...>` é campo obrigatório. As regras de fluxo estão em
`AGENTS.md` 2 e 10; aqui fica só a forma.

## 1. Regras de escrita (valem para todos os modelos)

1. **Só o que o próximo precisa para agir:** estado, com quem está a bola, próxima ação, ponteiros. Sem narrativa, sem histórico,
   sem justificativa que já está no doc do item.
2. **Um fato, um lugar.** Estado do item: quadro do topo do doc do item. A ordem: `plan.md`. Pendência de Windows:
   `windows-pending.md`. Contagens e medidas: relato ou parecer no doc da área. O que rodou por commit:
   `history/validation-log.md`. O que já se sabe: `findings.md`. Os outros textos apontam.
3. **Uma linha por item.** Frase com sujeito e verbo, sem "ver acima", "idem", "como dito" nem pronome sem referente.
4. **Campo vazio se escreve `nenhum`.** Campo omitido é erro de preenchimento, não "vazio".
5. **Identificadores, sempre na mesma forma:**
   - commit: 7 caracteres entre crases (`` `46d57e9` ``); faixa `` `base..head` ``;
   - seção: `` `doc.md` X.Y `` (sem `docs/`); código: arquivo e símbolo (`puller.cpp`, `DrainBack`), linha só em seção datada;
   - bloqueante e deixa: `<item>-B<n>` e `<item>-D<n>`, numerados por item, nunca renumerados; achado tardio leva `(tardio)`;
   - data `AAAA-MM-DD`; contagem `N casos / M asserções`; zip de logs pelo nome do arquivo.
6. **Afirmação técnica leva o grau** (`AGENTS.md` 5.4): `(verificado)`, `(medido)` ou `(hipótese)`. Ponteiro e estado não levam.
7. **Estado só com as palavras da seção 2.**
8. **Tamanho:** handoff de qualquer papel, até 40 linhas. Prompt e pedido, até 12 linhas. Relato: o bloco de 4.2. Passou
   disso, o excesso é conteúdo do doc da área, ou não é conteúdo. Os tetos em bytes estão em `tools/docs-check/budgets.tsv`.
9. **Não descreva o código em prosa.** O diff e a mensagem de commit dizem o que mudou; o texto diz o que eles não dizem.
10. **Substituiu, arquive.** A seção que a sua substitui vai para o registro no mesmo commit
    (`python3 -I tools/docs-check/docs_check.py archive docs/<doc>.md <rótulo>`).

## 2. Estados de um item (vocabulário fechado)

| Estado | Significa | A bola está com |
| --- | --- | --- |
| `aberto` | conhecido, sem pedido | planejador |
| `em desenho` | rascunho escrito ou em revisão; ainda não há desenho fechado | autor do rascunho ou revisor (dizer qual) |
| `desenho fechado` | fechamento commitado, sem prompt enviado | planejador |
| `em implementação` | prompt enviado | codador |
| `entregue` | relato commitado, sem parecer | revisor |
| `bloqueado` | parecer com [B] aberto (citar os ids) | codador, ou planejador se contestar |
| `aprovado` | parecer sem [B] aberto; falta validação (Windows, jogo, A/B) | usuário; o que falta está em `handoff-planner.md` 3 |
| `encerrado` | nada pendente (validado, ou não pede validação) | ninguém; sai do handoff |
| `parado` | deixado de lado de propósito; dizer o que o retoma | ninguém |
| `retirado` | item ou conclusão que caiu; dizer o motivo | ninguém |

Qualificador permitido depois do estado, separado por ponto e vírgula: o que falta ou o motivo, numa frase
(`aprovado; falta o A/B`). Não combine dois estados.

## 3. Handoff do papel (`handoff-planner.md`, `handoff-coder.md`, `handoff-reviewer.md`)

Só o que a próxima sessão do papel precisa para continuar. Não é diário nem lista de entregas: a ordem está em `plan.md`
e o estado de cada item, no quadro do doc da área. Entrega feita sai do handoff no commit seguinte.

```markdown
# Handoff: <papel>

Atualizado: <data> · `dev` no commit deste handoff

## 1. Agora
- Em curso: <item e o que falta> | nenhum.
- Próximo passo: <ação> · quem: <papel> · pronto quando: <condição>.
- Bloqueio: <qual, de quem depende> | nenhum.

## 2. Leia antes de agir
- `<doc.md>` <seção>: <por quê, em até 10 palavras>.

## 3. Aguardando validação
`windows-pending.md`.

## 4. Passagens em aberto
- Para <papel>: <o quê> · `<doc.md>` <seção> | `plan.md` 3.

## 5. Armadilhas desta tarefa
- <o que engana quem chega, em uma linha> | nenhuma.
```

O do planejador mantém os números 3 a 8 de antes (validação, passagens, decisões, aberto, retirado, armadilhas), cada um
com uma linha que aponta para `windows-pending.md`, `plan.md` ou `backlog.md`: docs antigos citam esses números.

## 4. Passagens entre papéis

O usuário leva a mensagem. A mensagem é curta porque o conteúdo está no repositório; ela não repete o doc.

### 4.1 Prompt ao codador (planejador)

```text
Papel: codador. Traga `<sha>` do `dev`.
Item: <id>, <título em até 8 palavras>.
Classe: <mecânica | localizada | contrato>, porque <motivo em uma frase>.
Especificação: `<doc.md>` <seção>.
Não fazer: <lista> | nada além do que a seção pede.
Pare: no fim da entrega; ou antes, se achar <condição do item> ou lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2.
```

### 4.2 Entrega do codador

O relato é uma subseção no doc do item, junto das outras do mesmo item; a mensagem ao planejador é o bloco abaixo. No mesmo
commit do relato: a linha do item no quadro do doc (estado `entregue`), a linha do `validation-log.md` e o `handoff-coder.md`.

```text
Item: <id>. Commits: `<base..head>` (<n> commits). Relato: `<doc.md>` <seção>.
Harnesses: <nome>: <N casos / M asserções>, <builds>; <...>.
Mutações: <k de k derrubadas por asserção; controle 0 de N> | nenhuma (sem teste novo ou mudado).
msvc-check: <linha final>.
Não compilou na nuvem: <arquivos> | nenhum.
Só o Windows confirma: <o quê>.
Custo esperado: <nenhum caminho por draw, report ou dispatch tocado> | <qual caminho, em quais jogos de referência, e a medida que falta>.
Lacunas locais decididas: <nome, lugar, forma> | nenhuma.
Parei por: fim da entrega | lacuna de contrato em `<arquivo>`, `<símbolo>`: <qual>.
```

Título da subseção: `### <id>.<n> Relato: <o que mudou> (codador, <data>; `<base..head>`)`.

**O relato é o bloco acima.** Abaixo dele só entra o que o diff e os commits não mostram, uma linha por ponto: desvio do
desenho e o motivo; lacuna decidida; o que foi tentado e não serviu; surpresa encontrada; número medido. Lista de arquivos
tocados, descrição do que cada função faz e resumo do desenho não entram. Relato novo do mesmo item arquiva o anterior.

**Leitura do planejador** (quando houver, logo depois do relato): `Veredito: <segue ao revisor | volta ao codador>.
Conferi: <o quê, com grau>. Discordo de: <ponto> | nada. Decisões locais: <aceitas | qual não>.` Sem resumir o relato.

### 4.3 Pedido ao revisor (planejador)

```text
Papel: revisor. Traga `<sha>` do `dev`.
Peça: <id>, <desenho | diff>; <nova | delta de <id>-B<n>>.
Faixa: `<base..head>`. Classe: <mecânica | localizada | contrato>.
Desenho ou fechamento: `<doc.md>` <seção>. Relato: `<doc.md>` <seção> | não há (desenho).
Já rodou, não repetir: `validation-log.md`, linha de <data> com `<sha>`.
Mecânicas desde o último lote: `<sha>`, `<sha>` | nenhuma.
Resposta: modelo 4.4; a resposta é o commit do parecer.
```

### 4.4 Parecer do revisor

Subseção no doc do item, junto das outras do mesmo item. No mesmo commit: a linha do item no quadro (estado `aprovado` ou
`bloqueado`), a linha do `validation-log.md` e o `handoff-reviewer.md`.

```markdown
### <id>.<n> Parecer do <desenho | diff | delta de <id>-B<n>> sobre `<sha>` (revisor, <data>)

**Veredito:** <aprovado | bloqueado>. [B] abertos: <ids> | nenhum.

- **[B] <id>-B<n>:** <invariante ou requisito violado>. Evidência: <arquivo, símbolo, caso>. Fecha quando: <condição verificável>.
- **[D] <id>-D<n>:** <hipótese, ponto cego ou risco>. Alternativa: <o que caberia>.
- **Fora do diff:** <achado, como foi encontrado, [B] ou [D]> | nada.

**Rodou:** <o quê, com contagem> | só leitura. **Não rodou:** <o quê e por quê>.
```

Um [B] diz o que o fecha; sem isso, quem corrige não sabe quando parar. Um [D] não volta ao revisor. O parecer não
descreve o diff nem repete o relato: só os achados e o que rodou.

### 4.5 Desenho fechado (planejador)

Subseção que substitui o rascunho e os ajustes; é a única que o codador lê.

```markdown
### <id>.<n> Desenho fechado (planejador, <data>; sobre `<sha>`)

- **Problema (verificado):** <fato, com arquivo e símbolo>.
- **Mecanismo:** <o que muda, em passos numerados>.
- **Dono, thread e lifetime:** <quem cria, quem usa, em que thread, quando morre> | não muda.
- **Não muda:** <caminhos, padrões e contratos que ficam como estão>.
- **Testes:** <caso, o que prova, a mutação que o derruba>.
- **Medidas e validação:** <harness; Windows: jogo e o que mostrar; A/B se houver custo>.
- **Deixas do revisor:** <id>-D<n>: <incorporada | descartada>, <motivo e grau>.
- **Pare se:** <condição que devolve o item ao planejador>.
```

### 4.6 Rodada no Windows (planejador ao usuário) e a linha do registro

```text
Build: `dev` em `<sha>`, Release. Braço pai (só se houver A/B): `vibeden.ps1 pai -Commit <sha>`.
1. <item>: <perfil e jogo ou filtro do tests.exe> · passa se: <o que o log ou a tela mostram>.
2. <...>
Envie: o zip de `logs -Pack`.
```

Rodada de medida: o pedido diz jogo, cena e perfil de cada partida e quantas por braço. A análise segue `perf-ledger.md` 0
(ferramenta, draws por quadro, tempo de quadro, repartição) e lança o resultado no saldo de `perf-ledger.md` 2 no mesmo commit.

Depois da análise, o planejador acrescenta a linha em `history/validation-log.md` (colunas no topo do arquivo), dizendo quais itens
da seção 3 do handoff a rodada validou, e tira esses itens da seção 3 no mesmo commit.

### 4.7 Linha de `findings.md` (quem pesquisou ou mediu)

Uma linha na tabela da área, até 400 bytes: `| <pergunta, como alguém a procuraria> | <resposta em uma frase> |
<verificado | medido | hipótese> | <`doc.md` rótulo, ou repositório e SHA> |`. Resposta que caiu não se apaga: ganha
"**retirada:** <motivo>" na mesma linha.

### 4.8 Mensagem de commit

```text
[EMULATOR CODE] <área>: <o que mudou>            (uma linha, até 100 caracteres; a marca só em commit que toca src/)

<por que, se o assunto não diz>                   (opcional; até 6 linhas no total)
Symptom: <o que se veria no jogo ou no log se este commit fosse o culpado>
```

