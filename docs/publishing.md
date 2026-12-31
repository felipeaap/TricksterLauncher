# Publicando updates

Como publicar uma atualização do jogo ou do launcher em produção.

A pasta `patch` do servidor (`C:\www\version\patch`) é a fonte única: os dois launchers leem dela.

- **Launcher antigo:** lê o `files.xml`, que é gerado pelo `run.bat`.
- **Launcher novo (este repositório):** lê o `manifest.json` assinado, em `C:\www\version\v2`, servido em `https://l.tricksterclassic.com/v2`.

O script `C:\TricksterCDN\publish-production.ps1` roda na máquina que guarda a chave de produção. Ele:

1. espelha `patch` → `v2` no servidor (`robocopy /MIR`), preservando o `Splash.exe`, o `manifest.json` e o `maintenance.txt` da `v2`;
2. aplica as exclusões do manifesto V2 e calcula o SHA-256 dos arquivos selecionados no servidor;
3. compara com o manifest publicado e, se algo mudou, assina localmente uma versão nova (versão atual + 1). A chave privada nunca sai da máquina;
4. publica o `manifest.json` por último, como troca atômica.

Parâmetros:

| Parâmetro | Efeito |
|---|---|
| *(nenhum)* | Sincroniza o mapa do legado e publica os arquivos do jogo no V2. |
| `-LegacyCacheOnly` | Sincroniza o mapa do legado sem espelhar a pasta nem assinar o V2. |
| `-VerifyAll` | Confere o MD5 de todos os arquivos do legado que constam no índice. |
| `-LauncherOnly -Launcher <exe>` | Publica apenas o executável do V2. |
| `-DryRun` | Só lista o que mudaria e não altera nada no servidor. |
| `-Pack` | Gera as cópias comprimidas que faltam e as oferece no manifest (veja [Cópias comprimidas](#cópias-comprimidas)). |
| `-Launcher <exe>` | Publica também um `Splash.exe` novo (auto-atualização dos jogadores). |

Na máquina de publicação, defina `TRICKSTER_PUBLISH_HOST`, `TRICKSTER_PUBLISH_USER` e `TRICKSTER_PUBLISH_KEY` com o servidor, o usuário SSH e o caminho local do arquivo de identidade. Também é possível informar `-RemoteHost`, `-User` e `-Key` na chamada. Os exemplos presumem que as variáveis estão configuradas.

---

## 1. Update do jogo (arquivos do cliente)

1. **No servidor (administrador):** copie os arquivos novos para `C:\www\version\patch` e rode o `C:\www\version\run.bat`. Isso atualiza o `files.xml`, ou seja, os jogadores do launcher antigo.
2. **Na máquina de publicação, simulação:**
   ```powershell
   C:\TricksterCDN\publish-production.ps1 -DryRun
   ```
   Confira se a lista de arquivos alterados e removidos bate com o patch.
3. **Publicação:**
   ```powershell
   C:\TricksterCDN\publish-production.ps1
   ```
4. **Conferência (opcional):** abra `https://l.tricksterclassic.com/v2/manifest.json` e veja se o campo `version` subiu.

**O que o jogador vê:**
- Na próxima vez que abrir o launcher ou clicar em Play, a versão nova é detectada e só os arquivos alterados são baixados.
- O Play fica bloqueado até todos os arquivos estarem presentes e com o hash conferido.

### Arquivos fora do manifesto V2

O publicador exclui exatamente os 654 caminhos de interface da auditoria de 15/12/2026. São 14 arquivos em `data/UI_nori` e 320 IDs de habilidade em cada uma das pastas `SkillsPanel/Compact` e `SkillsPanel/Wide`. O bloco `$buildV2Exclusions` de `tools/publish-production.ps1` contém a lista. A comparação considera equivalentes maiúsculas e minúsculas e os separadores `/` e `\`. Outros IDs, arquivos e pastas continuam elegíveis normalmente.

A simulação e a publicação completa usam o mesmo filtro antes de calcular os hashes. Ao assinar com `-LauncherOnly`, a lista reaproveitada do manifesto online também passa pelo filtro. O espelhamento físico, o XML e o mapa de cache do legado seguem as regras anteriores. Pacotes combinados usam o manifesto já assinado que acompanha o pacote.

Confira o conjunto de caminhos com `tests\V2ManifestExclusions.Tests.ps1`. Na saída de `-DryRun`, a contagem de exclusões representa os caminhos encontrados no disco. A ausência de um arquivo excluído reduz essa contagem.

### Cache do launcher antigo

O V2 já inclui o hash na URL. No legado, o [Worker e o guia de instalação](../server/legacy-cache/README.md) aplicam a mesma estratégia na CDN. Cada mapa em `C:\www\version\legacy-cache\v<N>.json` usa o último MD5 de cada caminho do XML presente no disco. A troca de `version.bin` seleciona o mapa. Quando falta um mapa, o Worker consulta a origem até a sincronização.

Instale `tools\publish-production.ps1`, `tools\Publish-LegacyMap.ps1` e `tools\publicar-com-cache.ps1` em `C:\TricksterCDN` junto do assinador existente `sign-hashlist.py`. O script normal sincroniza o mapa inclusive quando o V2 está atualizado. Para atualizar o mapa após rodar apenas o `run.bat`, use `C:\TricksterCDN\publish-production.ps1 -LegacyCacheOnly`.

Nos pacotes combinados, inclua `publicar-com-cache.ps1` e `Publish-LegacyMap.ps1` junto de `publicar-tudo.ps1` e `release.json`. Execute `publicar-com-cache.ps1 -Publicar` no servidor. O publicador original mantém as verificações e o rollback. A preparação do mapa ocorre antes da ativação da versão.

### Cópias comprimidas

Com `-Pack`, `server/packed/pack_files.py` roda no servidor (Python 3.14, prioridade baixa) e guarda em `v2\packed\<sha256>.zst` uma cópia zstd de cada arquivo que encolhe pelo menos 5%. O manifest passa a trazer `PackedSize` e `PackedHash` nesses arquivos.

- O launcher baixa a cópia, confere o hash dela, abre e confere o hash do arquivo. Se algo falhar, baixa o arquivo inteiro, como antes.
- Launchers mais antigos ignoram os dois campos e continuam com os arquivos inteiros. Por isso os arquivos inteiros ficam na `v2`.
- Só o que ainda não tem cópia é gerado. A primeira vez passa por todos os arquivos e ocupa cerca de 1 GB a mais no servidor. Nada é apagado: cópias antigas podem ser removidas à mão quando nenhum manifest as usa.
- A lista fica em `C:\TricksterCDN\packed.json`, e o `sign-hashlist.py` a usa em qualquer publicação. Um arquivo publicado sem `-Pack` sai inteiro até a próxima vez com ele.

## 2. Update do launcher (`Splash.exe`)

1. A mudança entra por PR. O CI (**Windows Build & Test**) precisa passar antes do merge.
2. Compile o Release a partir do `main` atualizado e rode os testes:
   ```powershell
   msbuild "Trickster Launcher.sln" /p:Configuration=Release /p:Platform=x86
   Output\Tests\TricksterLauncherTests.exe
   ```
3. Teste a auto-atualização no CDN local (`C:\TricksterCDN`):
   - suba o servidor com `start-cdn.ps1`;
   - publique o exe com `publish-manifest.ps1`, que usa a chave de **teste**;
   - abra um `Splash.exe` antigo em `C:\TricksterCDN\client` e confirme que ele se troca pelo novo e reabre.
4. Envie o exe ao **VirusTotal** e só siga se não houver detecções relevantes (veja [antivirus.md](antivirus.md)).
5. Publique:
   ```powershell
   C:\TricksterCDN\publish-production.ps1 -Launcher <caminho do Splash.exe>
   ```
   O `-DryRun` também aceita `-Launcher`.
6. **Launcher antigo:** no servidor, faça backup do `C:\www\version\patch\Splash.exe`, troque-o pelo exe novo e rode o `run.bat`. Na máquina de publicação, execute `C:\TricksterCDN\publish-production.ps1 -LegacyCacheOnly`.

O launcher em execução baixa o exe novo, confere o hash que está no manifest assinado, troca o próprio arquivo e reabre sozinho.

## 3. Manutenção

O arquivo `C:\www\version\v2\maintenance.txt` controla o modo de manutenção do launcher novo:

- `true`: mostra "Maintenance" e bloqueia o Play.
- `false`: libera o Play.

O script de publicação não altera esse arquivo. O launcher antigo tem um controle próprio, separado deste.

## 4. Rollback

Não existe "voltar versão": a versão do manifest só sobe. Para desfazer:

- **Arquivos do jogo:** restaure os arquivos antigos em `patch`, rode o `run.bat` e publique de novo. Sai uma versão nova com o conteúdo antigo.
- **Launcher:** publique o exe anterior com `-Launcher <exe anterior>`. Guarde sempre o exe de cada release (por exemplo, em `C:\TricksterCDN\release\`).

## 5. Quando um jogador não consegue conectar

O launcher explica a falha na própria tela e tenta de novo sozinho: em 10 s, 20 s e 40 s, depois a cada 60 s. Também há um botão **Retry now**. O motivo técnico aparece ao passar o mouse sobre a dica e fica gravado em `LauncherData\logs\launcher_error.log`, em linhas `[net:...]`:

| Linha no log | Causa provável | O que o jogador faz |
|---|---|---|
| `[net:network] ... DNS lookup failed` | O provedor ou o DNS não resolve o domínio | Trocar o DNS (1.1.1.1 / 8.8.8.8) ou testar outra rede |
| `[net:network] ... connection refused, blocked or dropped` / `timed out` | Firewall, antivírus, VPN ou rede ruim | Liberar o `Splash.exe` no firewall e no antivírus, testar sem VPN |
| `[net:certificate] ...` | Data e hora erradas, ou antivírus inspecionando HTTPS | Acertar o relógio, desligar a inspeção de HTTPS do antivírus |
| `[net:http] ... HTTP 403` / `429` | O Cloudflare bloqueou o IP do jogador | Testar sem VPN e conferir as regras de segurança do Cloudflare |
| `[net:http] ... HTTP 5xx` | O servidor ou o Cloudflare está com problema | Conferir o VPS |

Um certificado só é aceito se o OpenSSL o validar. Se o OpenSSL recusar, o launcher pede uma segunda opinião ao próprio Windows, que sabe baixar certificados raiz que faltam no PC. O nome do servidor é sempre conferido.

**Servidor reserva:** `CdnBackups`, em `Source/NewLauncher/ProductionConfig.h`, lista endereços tentados em ordem quando o principal falha (por exemplo, um subdomínio fora do Cloudflare). Hoje a lista está vazia. Um endereço reserva precisa servir exatamente os mesmos arquivos da `v2`. A assinatura do manifest e o hash de cada arquivo tornam qualquer espelho seguro. Também dá para configurar um reserva por instalação, com `cdn_backups` no `config.json`.

## 6. Cuidados

- **Só publique com o patch completo.** O script espelha o estado atual da pasta `patch`, inclusive um patch pela metade. Arquivos apagados do `patch` também são apagados da `v2`.
- **Janela curta durante a publicação.** Enquanto os arquivos são copiados, o manifest antigo continua no ar. Um jogador que baixe exatamente nesse momento pode ter um arquivo recusado pelo hash. O launcher tenta de novo e resolve depois que o manifest novo entra. Para patches grandes, use o modo de manutenção.
- **A chave de produção (`C:\TricksterKeys\production\private_key.pem`) é insubstituível.** Os launchers só aceitam manifests assinados por ela. Se ela for perdida, não há como publicar updates sem distribuir um launcher novo manualmente. Mantenha uma cópia offline (pendrive ou cofre de senhas). Ela **nunca** deve ir para o servidor nem para este repositório.
- **Nunca use a chave de teste (`C:\TricksterCDN\keys`) em produção.**
