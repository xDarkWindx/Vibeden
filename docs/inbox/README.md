# Caixa de entrada dos papéis

O planejador escreve aqui o pedido em aberto de cada papel, no lugar de o usuário copiar um bloco de texto do chat. Para
passar um pedido, o usuário diz ao agente só: **"leia `docs/inbox/<papel>.md` no `dev` e faça"**.

- `coder.md` e `reviewer.md`: **um pedido por vez**, o atual. O arquivo é reescrito a cada pedido novo; o histórico é o
  git. Vazio ("nada em aberto") quando não há pedido.
- O pedido aponta para o desenho no doc do item, como os modelos de `handoff-template.md` 4.1 e 4.3; não repete o doc.
- Quem atende não edita a caixa: relata no doc do item e no `validation-log.md`, como sempre.
