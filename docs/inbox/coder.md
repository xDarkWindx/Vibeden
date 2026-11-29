# Pedido em aberto ao codador

Delta do `EDEN_REPORT_VERSION_READ` (`critical-path-study.md` 10.97): dividir o `Fallback::Untracked`
(`report_versions.h:159`, contado em `vk_rasterizer.cpp:3643`) pelos motivos (report desalinhado, report fora de
pacote postado, faixa de WFI, mais de 4 faixas, outro) e fechar o dominante, se a versão puder valer nele.
