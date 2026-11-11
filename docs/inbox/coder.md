# Pedido em aberto ao codador

Escrito pelo planejador em 2026-11-11.

```text
Papel: codador. Traga o commit do `dev` que traz este arquivo.
Item: P-1, D1 e D3 do Ocarina andando (relógio de GPU nativo e dois diagnósticos).
Classe: contrato (P-1 muda o padrão do tempo que todo título nativo lê); D1 e D3 são localizadas, só estatística.
Especificação: `docs/ocarina-walk-design.md` 9.1, 9.2 e 9.3. Um commit por item, nessa ordem.
Não fazer: D2 (seção 10, em revisão); pular envio de imagem; descartar escrita de registrador; nada das seções 3 a 6; nada além do que a seção 9 pede.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" de 9.1 a 9.3 ou em lacuna de contrato (`AGENTS.md` 2).
Resposta: modelo 4.2, com o relato como seção nova no fim de `docs/ocarina-walk-design.md`.
```

Acrescentado em 2026-11-11, depois do parecer do delta de D2:

```text
Item: D2 (o pior intervalo entre presents e os totais por período).
Classe: contrato, porque passa dado entre a thread que constrói pipelines e a que fecha o quadro.
Especificação: `docs/ocarina-walk-design.md` 12. Um commit, depois de P-1, D1 e D3; se aquela entrega já saiu, entrega seguinte.
Não fazer: nada além da seção 12.
Pare: no fim da entrega; ou antes, numa das condições de "Pare se" da seção 12.
```
