# Handoff: revisor

Atualizado em 2026-11-22. VM-0-D3 revisto em 7.10.41 e delta do SP-T em 32.128.

## 1. Agora

- VM-0-D3 bloqueado por VM-0-B1 e B2 (7.10.41). Corrigir a comparação com o coletor e garantir uma só
  geração por retrato antes da caminhada.
- SP-T bloqueado por SP-T-B1 (32.128). O hit do MD lê vivo, e a lista copiada pode disparar DMA em E.
  O parecer leva proposta de portão e teste ao planejador. B2 e B3 fechados no desenho.
- 1A/1B parados por 32.117/32.119. Camada 2 aprovada como direção, com desenho próprio.
- Blocos Críticos 1 a 4 aprovados no diff. Evidência da rodada Windows em 32.115.

## 2. Aguardando validação

- SP Etapa 0 lida (32.119). A SP-T-M de 32.126 é triagem. O poll pulado e os novos portões afetam a fatia em sentidos opostos (32.128).
- A correção de listas de 32.115 segue na frente aplicável enquanto o desenho SP fecha.

## 3. Passagens em aberto

- Próximas passagens: VM-0-B1/B2 (7.10.41) e SP-T-B1 (32.128).
