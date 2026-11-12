# Modelos de handoff e de passagem

Leia só o modelo que vai preencher. Cada modelo é um bloco para copiar; `<...>` é campo obrigatório. As regras de fluxo estão em
`AGENTS.md` 2 e 10; aqui fica só a forma.

## 1. Regras de escrita (valem para todos os modelos)

1. **Só o que o próximo precisa para agir:** estado, com quem está a bola, próxima ação, ponteiros. Sem narrativa, sem histórico,
   sem justificativa que já está no doc do item.
2. **Um fato, um lugar.** Estado do item: quadro do topo do doc do item. Pendência de Windows: `handoff-planner.md` 3. Contagens e
   medidas: relato ou parecer no doc do item. O que rodou por commit: `history/validation-log.md`. Os outros textos apontam.
3. **Uma linha por item.** Frase com sujeito e verbo, sem "ver acima", "idem", "como dito" nem pronome sem referente.
4. **Campo vazio se escreve `nenhum`.** Campo omitido é erro de preenchimento, não "vazio".
5. **Identificadores, sempre na mesma forma:**
   - commit: 7 caracteres entre crases (`` `46d57e9` ``); faixa `` `base..head` ``;
   - seção: `` `doc.md` X.Y `` (sem `docs/`); código: arquivo e símbolo (`puller.cpp`, `DrainBack`), linha só em seção datada;
   - bloqueante e deixa: `<item>-B<n>` e `<item>-D<n>`, numerados por item, nunca renumerados; achado tardio leva `(tardio)`;
   - data `AAAA-MM-DD`; contagem `N casos / M asserções`; zip de logs pelo nome do arquivo.
6. **Afirmação técnica leva o grau** (`AGENTS.md` 5.4): `(verificado)`, `(medido)` ou `(hipótese)`. Ponteiro e estado não levam.
7. **Estado só com as palavras da seção 2.**
8. **Tamanho:** handoff do codador e do revisor, até 40 linhas; do planejador, até 110. Prompt e pedido, até 12 linhas. Passou
   disso, o excesso é conteúdo do doc do item.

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

A numeração das seções é fixa: outros docs citam `handoff-planner.md` 3 e 6.

```markdown
# Handoff: <papel>

Atualizado: <AAAA-MM-DD> · `dev` em `<sha>` · `main` em `<sha>` (<marco>)

## 1. Agora

- Em curso: <item> · com <papel ou usuário> · volta: <o que se espera de volta>. | nenhum
- Próximo passo: <uma ação> · quem: <papel> · pronto quando: <critério verificável>.
- Depois, em ordem: <itens, separados por ponto e vírgula>. | nenhum
- Bloqueio: <o que impede e de quem depende>. | nenhum

## 2. Leia antes de agir

- `<doc.md>` <seção>: <por quê, em meia linha>.        (máximo 5 linhas; `AGENTS.md` e este arquivo não entram)

## 3. Aguardando validação

| Item | Falta mostrar | Relato |
| --- | --- | --- |
| <id> | <harness, jogo ou A/B, e o que conta como passou> | `<doc.md>` <seção> |

## 4. Passagens em aberto

- Para <papel>: <item> · `<sha>` · espera: <relato | parecer | rodada>. | nenhum

## 5. Decisões vigentes

| Decisão | O que a derrubaria | Fonte |
| --- | --- | --- |

## 6. Aberto

| Item | Prioridade | Fonte |
| --- | --- | --- |

## 7. Retirado

| Conclusão | Por que caiu |
| --- | --- |

## 8. Armadilhas desta tarefa

- <o que já fez alguém errar aqui>.
```

Regras do handoff:

- **Seção 1** é a única obrigatória por inteiro: quem ler só ela não erra o próximo passo. Um "próximo passo" só; o resto vai em
  "Depois".
- **Seção 3** existe só no handoff do planejador e aponta para `docs/windows-pending.md`, o lote Windows, lugar único
  dessas pendências (desde 2026-11-12). Nos outros: `nenhum`.
- **Seção 5** guarda só decisão que muda o que o próximo faz; a evidência fica na fonte, não se copia.
- **Seção 6** aponta para `docs/backlog.md`, que guarda o que não tem pedido nem dono. Item que ganhou pedido sai daqui e passa a valer o quadro do doc dele.
- **Seção 7**: no máximo 5 linhas, as mais recentes; as demais ficam no doc do item.
- **Seção 8**: só as desta tarefa. As gerais estão em `AGENTS.md` 11.
- **Não entram:** lista de commits feitos, contagens, texto de parecer, "entrega anterior", como rodar os harnesses
  (`AGENTS.md` 6).
- Item que muda para `encerrado` sai do handoff no mesmo commit.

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

Um [B] diz o que o fecha; sem isso, quem corrige não sabe quando parar. Um [D] não volta ao revisor.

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
