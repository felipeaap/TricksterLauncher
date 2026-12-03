# Antivírus: falsos positivos do launcher

O launcher baixa arquivos e troca o próprio executável. Sem assinatura digital, isso
se parece com um "dropper", e é por isso que alguns antivírus acusam o `Splash.exe`.

## O que já foi feito no código
- **Sem auto-elevação**: o launcher não se relança mais como administrador (`runas`).
  Se a pasta não for gravável (ex.: `C:\Program Files`), ele avisa o jogador para
  instalar em outra pasta.
- **Self-update verificado**: o hash do novo launcher vem do `manifest.json`
  **assinado** (campo `launcher`), não do `launcher.txt` sem assinatura.
- **Updater mais estrito**: o `LauncherUpdater.exe` não substitui o exe se o launcher
  antigo ainda estiver rodando e só aceita saída limpa no teste de saúde.
- **Defaults seguros**: `use_ssl=true` e `manifest_require_signature=true`.
- **Identidade do binário**: VERSIONINFO completo, versão única por build
  (`2.0.0.<run_number>` via CI), manifest `asInvoker`, CFG, SafeSEH, sem caminho
  local de PDB embutido (`/PDBALTPATH`).

## Checklist a cada release
1. Gerar o build pelo CI (não distribuir builds locais: versões diferentes com o
   mesmo número confundem a reputação).
2. Enviar o `Splash.exe` e o `LauncherUpdater.exe` ao VirusTotal e anotar as detecções.
3. Para cada antivírus que acusar, enviar como **falso positivo**:
   - Microsoft Defender: https://www.microsoft.com/en-us/wdsi/filesubmission
     (escolher "Software developer", marcar "Incorrectly detected").
   - Avast / AVG: https://www.avast.com/false-positive-file-form.php
   - Kaspersky: https://opentip.kaspersky.com/ (Submit for re-analysis)
   - ESET: e-mail para samples@eset.com com o assunto "False positive".
   - Bitdefender: https://www.bitdefender.com/consumer/support/answer/29358/
   - Norton/Symantec: https://submit.norton.com/
4. Distribuir sempre o mesmo exe (o mesmo hash) por um tempo; a reputação no
   SmartScreen e nos antivírus cresce com downloads do mesmo arquivo.

## Solução definitiva: assinatura de código
Quando houver certificado (Azure Trusted Signing, ou OV/EV de Sectigo/DigiCert):
1. Criar os secrets `CODESIGN_PFX_BASE64` e `CODESIGN_PFX_PASSWORD` no repositório.
2. Criar a variável de repositório `ENABLE_SIGNING=true`.
3. O passo "Sign binaries" do workflow `windows-build.yml` passa a assinar os dois
   executáveis com timestamp SHA-256.

Para Azure Trusted Signing, troque esse passo pela action `azure/trusted-signing-action`.
