# Pedido em aberto ao codador

## Temas Qt · continuação da entrega 2

Trabalhe na branch `ui/temas-v1`. O contrato está em [desenho-tecnico-ui-temas.md](../desenho-tecnico-ui-temas.md), seções 3, 7, 8 e 10, incluindo o relato 2.1 e os metadados locais.

1. Assuma os commits de implementação já existentes na branch e confira o leitor, o esquema e os metadados de catálogo contra o desenho. Trate-os como código pendente de revisão, com a faixa inicial `5c60bfac..f7bf66dc`. Entregue qualquer correção em commits de delta.
2. Feche o bloco de manifestos da entrega 2. Confira a resolução de layouts e variantes e os diagnósticos por campo. Valide a descoberta e os recursos locais dos pacotes antes de expô-los ao host Qt.
3. Cubra o caso do Pokopia com `main` dentro de `updates/655360/exefs/`. A ordem do título é nome personalizado, título do loader, ID conhecido em 16 dígitos e, por fim, nome da pasta. Exercite ID zero, ícone inválido e busca pelo nome personalizado ou ID. Compare caminho e ID de boot antes e depois. Registre a evidência disponível e o que depender do Windows.

Envie o delta para revisão ao fechar este bloco. O editor de metadados NUP é trabalho futuro.
