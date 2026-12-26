# Veyra Manager

Gerenciador de perfis para PS5 desbloqueado: foto que se mexe, nome, saves e troféus de cada usuário, direto na TV.

*A profile manager for jailbroken PS5 consoles: animated avatars, names, saves and trophies. The app is in Brazilian Portuguese.*

![Tela de um perfil](docs/perfil.png)

> [!WARNING]
> **Versão de teste.** Só foi usada em um PS5, na firmware **14.23**. Ela mexe nos saves e nos perfis do console: faça
> backup do que for importante antes, e use por sua conta e risco. **Não entre na PSN** com o console desbloqueado.

## O que ele faz

| | |
|---|---|
| **Foto** | Envie do celular por QR code. GIF e PNG animado **se mexem** na tela inicial; JPG, PNG e WebP ficam parados. |
| **Nome** | Muda o nome do perfil neste PS5 (não o ID da PSN). Até 16 letras; com acento, cada uma conta como 2. |
| **Ícone de verificado** | Um selo ao lado do nome na troca de usuário. É só visual e só aparece neste console. |
| **Saves** | Copia de um perfil para outro, um jogo ou todos, e desfaz a última cópia. |
| **Troféus** | Mostra os troféus de cada jogo e desbloqueia um ou todos. |
| **Backup no USB** | Guarda a foto, o nome, o ícone e os saves de um perfil, e restaura depois. |
| **Voltar ao original** | Devolve a foto, o nome e o ícone que o perfil tinha antes. |

| Saves de outro perfil | Troféus de um jogo |
|---|---|
| ![Saves de outros perfis](docs/saves.png) | ![Troféus](docs/trofeus.png) |

As imagens são do teste no PC, com perfis e jogos inventados.

## O que já foi testado

| | No console (14.23) |
|---|---|
| Instalar, abrir o app e foto animada | Funciona |
| Ver os troféus | Funciona |
| Ícone de verificado | Só aparece no perfil **ligado à PSN**. Nos perfis locais, ainda não. |
| Copiar saves entre perfis | Foi refeito e **ainda não foi confirmado**: teste primeiro com um jogo pouco importante |
| Desbloquear troféus, backup no USB, tela de abertura | Só testados no PC |
| Outras firmwares | Não testadas. As ferramentas usadas conhecem até a 14.42 |

## O que você precisa

- PS5 desbloqueado, com um carregador de ELF na porta **9021** e com apps homebrew abrindo normalmente (kstuff ligado).
- Celular ou computador na mesma rede, para enviar as fotos.
- Para o backup, um pen drive ou HD em exFAT ou FAT32.

## Como instalar

1. Baixe o `VeyraManager.elf` em [**Releases**](https://github.com/odevnicolas/veyra-manager/releases).
2. Ligue o PS5, faça o desbloqueio e fique na **tela inicial**, sem jogos abertos.
3. Envie o arquivo para o IP do PS5, na porta **9021**, com o programa que você já usa para enviar payloads. No Linux ou
   no Mac, também dá pelo terminal:

   ```sh
   nc IP_DO_PS5 9021 < VeyraManager.elf
   ```

4. Espere o aviso **"Veyra Manager ligado!"** e abra o ícone em **Mídia**, na tela inicial.

**Envie o arquivo toda vez que ligar o PS5.** O ícone continua lá, mas a foto só se mexe e o app só funciona com o Veyra
ligado. Se você usa um carregador automático de payloads, coloque o arquivo nele.

Para atualizar, envie a versão nova por cima.

## Como usar

- **Trocar a foto:** abra o perfil, entre em **Foto** e escolha **Enviar do celular**. Aponte a câmera para o código, com o
  celular no mesmo Wi-Fi, e escolha a imagem. O limite é de 32 MB
  e, para GIF, 2048 × 2048.
- **Trocar o nome ou o ícone:** mude e **feche o app**. A tela inicial reinicia para aplicar.
- **Copiar um save:** entre em **Saves**, escolha o jogo e o perfil que vai receber. Se quem vai receber não tiver nenhum
  save no console, abra um jogo nesse perfil e salve uma vez antes.
- **Save de PS4:** só é copiado se o outro perfil já tiver um save do mesmo jogo.
- **Fazer backup:** conecte o USB e entre em **Backup no USB**.

> [!CAUTION]
> **Troféus não têm volta.** O app não consegue bloquear de novo. Se esse PS5 entrar na PSN depois, eles vão para a sua
> conta com a data do dia, e a Sony pode banir a conta ou o console.

## A tela ficou preta. Travou?

Não. Quando você muda o nome ou o ícone, ou envia uma versão nova por cima de outra, a tela inicial do PS5 precisa
reiniciar. O Veyra avisa antes, a tela fica preta por alguns segundos e volta sozinha. Não desligue o console.

## Deu problema?

| O que aparece | O que fazer |
|---|---|
| "O Veyra Manager não está ligado" | Envie o `VeyraManager.elf` de novo. |
| "outro app já mudou a tela inicial" | Outro programa mexe na mesma parte do sistema. Reinicie o PS5 e envie só o Veyra. |
| O nome ou o ícone não mudou | Se houver um tema do PS5 Themes aplicado, reinicie o PS5. |
| "Abra um jogo nele, salve uma vez" | O perfil que vai receber ainda não tem saves. Faça isso e copie de novo. |
| Bolinhas coloridas no lugar dos troféus | O PS5 não tem aquele ícone onde o Veyra procura. Conte a sua firmware em uma issue. |

Para avisar de um erro, abra uma [**issue**](https://github.com/odevnicolas/veyra-manager/issues) com:

- a sua firmware e o desbloqueio que você usa;
- o que você fez, o que esperava e o que aconteceu;
- o arquivo `/data/veyra-manager/log.txt`, que você pega por FTP.

O log mostra os números dos perfis, nomes de jogos e mensagens do sistema. **Olhe antes de publicar.**

## O que ele muda no console

- **`/data/veyra-manager`**: o app, as suas fotos, o log e uma cópia do que cada perfil tinha antes.
- **O ícone em Mídia**: os arquivos dele em `/user/app/PPSA97243` e `/user/appmeta/PPSA97243`, e a pasta vazia
  `/system_ex/app/PPSA97243`, onde o app é ligado até o PS5 reiniciar.
- **O nome e o selo**: só do perfil que você mudar.
- **Os saves**: só os que você copiar ou restaurar. O save que estava lá fica guardado para desfazer.
- **A foto animada**: nada no disco do sistema. Ela roda na memória da tela inicial e some quando o PS5 reinicia.

**Na sua rede:** o Veyra abre uma página na porta 8097 para receber as fotos. Quem estiver na mesma rede consegue ver os
nomes e as fotos dos perfis e enviar imagens. Mudar perfis, saves e troféus só é possível no próprio PS5.

O Veyra não envia nada para a internet.

### Para tirar

1. No app, use **Voltar ao original** em cada perfil que você mudou, feche o app e espere a tela inicial voltar.
2. Apague o ícone em Mídia, como qualquer outro app.
3. Reinicie o PS5 e, por FTP, apague a pasta `/data/veyra-manager`. As suas fotos e os saves guardados para desfazer vão
   junto.

## Compilar

Precisa de [Docker](https://www.docker.com/) e, no Windows, do Git Bash. A primeira vez demora, porque baixa as ferramentas.

```sh
bash build.sh    # out/VeyraManager.elf
bash test.sh     # testa o serviço em um console inventado
bash shots.sh    # usa o app com um controle inventado e salva as telas em out/shots
```

| Pasta | O que tem |
|---|---|
| `src/` | O app que aparece na TV (C++) |
| `servico/` | O programa que liga tudo: perfis, saves, página do celular e a parte que entra na tela inicial (C) |
| `assets/` | Logo, ícones e a imagem de abertura |
| `tests/`, `host/` | O console inventado e os testes |
| `docker/` | As ferramentas de compilação, com versões fixas |

## Créditos

O Veyra existe graças a quem abriu o caminho antes:

- [ps5-homebrew-ui](https://github.com/BlackBearRevived/ps5-homebrew-ui), do BlackBearReloaded: a interface e os sons do app.
- [LiveShell](https://github.com/ZiZc3/LiveShell), do ZiZc3: como fazer a foto se mexer na tela inicial.
- [AniketosHEN](https://github.com/xS3Cx/AniketosHEN) e [onionHEN](https://github.com/aydencharles/onionHEN): como entrar na tela
  inicial, e as funções dos troféus.
- [PS5 Themes](https://github.com/Blaze414/ps5-theme), do Blaze414, e [ZhiThemes](https://github.com/itsRealZhi/ZhiThemes), do Zhi:
  a base do app e como ler os ícones do console.
- [garlic-savemgr](https://github.com/earthonion/garlic-savemgr), do earthonion, e
  [ps5upload](https://github.com/phantomptr/ps5upload), do phantomptr: como os saves funcionam.
- [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk), [elfldr](https://github.com/ps5-payload-dev/elfldr) e
  [offact](https://github.com/ps5-payload-dev/offact), do John Törnblom e do ps5-payload-dev.

As bibliotecas e as licenças delas estão em [TERCEIROS.md](TERCEIROS.md).

## Licença

[GPL-3.0-or-later](LICENSE). Sem garantia de nenhum tipo.

Projeto de fã, sem ligação com a Sony. "PlayStation" e "PS5" são marcas da Sony Interactive Entertainment. Nenhum arquivo
da Sony vem no Veyra: os ícones dos troféus são lidos do próprio console.
