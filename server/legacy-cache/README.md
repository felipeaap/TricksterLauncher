# Cache do launcher antigo

O Worker recebe as URLs do executável, consulta a versão vigente na origem e pede à CDN cada arquivo com o MD5 que consta no `files.xml`. O MD5 serve como identificador de cache do protocolo legado. A assinatura e o SHA-256 do V2 permanecem independentes. A DLL e os executáveis permanecem intactos.

## Configurar uma vez

1. No painel da zona `tricksterclassic.com`, confirme que o registro DNS de `l` está **Proxied**. Mantenha o servidor atual como origem.
2. Em **Caching → Cache Rules**, configure **Cache de Patch do Launcher** com **Eligible for cache** e **Edge TTL** de um dia. Mantenha a chave padrão, que inclui a query string. O Worker acrescenta `h` na requisição interna.

   ```text
   (http.host eq "l.tricksterclassic.com"
    and starts_with(http.request.uri.path, "/patch/")
    and starts_with(http.request.uri.query, "h="))
   ```

3. Coloque **Legacy Launcher - Cache Protection** em último lugar com **Bypass cache**. Assim os índices e os downloads sem hash consultam a origem mesmo se a requisição passar sem executar o Worker.

   ```text
   (http.host eq "l.tricksterclassic.com" and
     (http.request.uri.path in {"/version.bin" "/files.xml"} or
      starts_with(http.request.uri.path, "/legacy-cache/") or
      (starts_with(http.request.uri.path, "/patch/") and
       not starts_with(http.request.uri.query, "h="))))
   ```

4. Deixe desativado o cache da resposta final do próprio Worker. Verifique se já existe outro Worker responsável pelas três rotas listadas abaixo. Caso exista, integre as duas lógicas antes de substituir uma rota em uso.
5. A partir de `C:\TricksterCDN\legacy-worker`, use uma das opções de implantação.

### Pelo painel

Em **Workers & Pages**, crie um Worker do tipo módulo chamado `trickster-legacy-cache`. Cole todo o [worker.mjs](worker.mjs) no editor, salve e publique. Em **Settings → Domains & Routes → Add → Route**, selecione a zona `tricksterclassic.com` e adicione as três rotas abaixo. Use **Route**, mantenha o subdomínio no servidor atual e desative a URL de teste `workers.dev`.

```text
l.tricksterclassic.com/patch/*
l.tricksterclassic.com/version.bin*
l.tricksterclassic.com/files.xml*
```

Nas três rotas, selecione **Fail open (proceed)** para manter os downloads disponíveis se o Worker atingir o limite diário. O asterisco nos índices inclui URLs com parâmetros. O código confere o nome exato. Deixe `/v2/*` fora dessas rotas. Nenhum namespace KV, token de purge, segredo no launcher ou alteração no Nginx é necessário.

### Pelo terminal

O [wrangler.toml](wrangler.toml) já declara o Worker e as três rotas. Com acesso à conta da zona e permissão de editar Workers e rotas, basta executar uma vez após a configuração de cache.

```powershell
Set-Location C:\TricksterCDN\legacy-worker
npx --yes wrangler@4.173.1 login
npx --yes wrangler@4.173.1 deploy
```

Após a implantação pelo terminal, confira no painel se as três rotas usam **Fail open (proceed)**.

## Verificar

```powershell
C:\TricksterCDN\legacy-worker\Test-LegacyWorker.ps1
```

O teste compara `version.bin`, a última versão do XML, a entrada do mapa e o MD5 da DLL pública pela URL original. Também exige os cabeçalhos do Worker e imprime o SHA-256 da DLL. Para verificar o servidor antes da ativação, use `-BeforeActivation`. Esse modo consulta diretamente a URL com hash.

| Cabeçalho X-Legacy-Cache | Significado |
|---|---|
| `index` | O Worker buscou o índice sem usar cache. |
| `v28; h=44e29fd5204f83c50dc1654c18496fc7` | Exemplo da DLL da versão 28. A chave interna usa o MD5. |
| `no-map` | Versão ou mapa indisponível. O download consulta a origem sem cache. |
| `unmapped` | O arquivo não está no mapa. Verifique o XML e a pasta do patch. |

## Publicar as próximas versões

- **Rotina normal**. No servidor, atualize `patch` e rode `run.bat`. Na máquina de publicação, rode `C:\TricksterCDN\publish-production.ps1 -DryRun` e confira as diferenças. O comando sem parâmetros sincroniza o mapa e executa a publicação normal do V2. Use `-LegacyCacheOnly` para sincronizar somente o mapa, inclusive se o V2 for publicado por outro processo. O modo `-LauncherOnly` preserva o legado.
- **Pacote combinado**. Inclua `C:\TricksterCDN\publicar-com-cache.ps1` e `C:\TricksterCDN\Publish-LegacyMap.ps1` na pasta do pacote, ao lado de `publicar-tudo.ps1`, `release.json` e `cliente\`. No servidor, execute `.\publicar-com-cache.ps1` para conferir. Para publicar use `.\publicar-com-cache.ps1 -Publicar` como administrador. O script valida o pacote com o publicador original, prepara o mapa da próxima versão e chama a publicação com as verificações e a recuperação originais. Esse fluxo atende ao formato de substituição dos arquivos existentes. Para adições e remoções use a rotina normal.
- **Apenas run.bat**. A ferramenta antiga só gera os índices. Até a sincronização do mapa, os downloads da versão nova vão à origem. Execute `C:\TricksterCDN\publish-production.ps1 -LegacyCacheOnly` na máquina de publicação. Pode repetir esse comando sem alterar a versão.
- **Reversão**. Publique os bytes anteriores em uma versão nova. Mapas publicados são imutáveis. O sistema rejeita conteúdo diferente com o mesmo número. Se uma publicação combinada falhar antes de mudar a versão, o mapa preparado fica inativo. Para desativar o Worker, remova as rotas e aplique **Bypass cache** temporariamente a `/patch/*` para evitar reutilização das URLs antigas.

Cada download consulta o pequeno `version.bin` na origem. O mapa fica em memória por versão e por instância do Worker. Downloads com Range continuam sendo transmitidos em fluxo. Verifique o volume diário de requisições e o uso de CPU do plano de Workers, especialmente em instalações completas. A atualização de arquivos ocorre antes da mudança dos índices. Use a janela de manutenção para patches grandes. Uma cópia já guardada no computador antes da ativação pode continuar válida até vencer.

## Testes locais

Com Node.js 24, instale as dependências dentro desta pasta com `npm install --prefix .`, rode `npm test` e `npm run build`. O build usa o modo de simulação do Wrangler. O teste PowerShell fica em `tests\LegacyMap.Tests.ps1` no repositório do launcher.

Consulte a documentação de [rotas](https://developers.cloudflare.com/workers/configuration/routing/routes/), [cache de subrequisições](https://developers.cloudflare.com/cache/interaction-cloudflare-products/workers/), [chaves de cache](https://developers.cloudflare.com/cache/how-to/cache-keys/), [Cache Rules](https://developers.cloudflare.com/cache/how-to/cache-rules/settings/) e [limites do plano](https://developers.cloudflare.com/workers/platform/limits/).
