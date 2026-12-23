# Console Hub

Reúne, num único site, os hosts de exploit que eu usava separados. Abra a página
inicial no navegador do próprio console e escolha PS3 ou PS4.

```
index.html          Menu inicial: PS3 ou PS4
ps3/                PS3Xploit Flash Writer 4.93 (gravar/patchar NOR/NAND)
ps4/
  index.html        Submenu do PS4 (por firmware)
  x14/              GoldHEN 14.00/14.02 — host próprio (12.00–14.02)
  raw/              RAW GAME — jailbreak com detecção automática de firmware
  gamerhack/        Coleção GamerHack 5.05–14.02 + restaurador de host
```

Cada subpasta é o projeto original **sem alterações** — mantém os arquivos,
créditos e licenças de quem fez. Os dois únicos arquivos novos são os menus
(`index.html` da raiz e de `ps4/`).

## Créditos

- **ps3/** — PS3Xploit Team, Evilnat, kostirez1, littlebalup, Joonie.
- **ps4/raw/** — raw13g (licença MIT em `ps4/raw/LICENSE`).
- **ps4/gamerhack/** — GamerHack (@GamerHack93) e a comunidade PS4.
- **ps4/x14/** — host próprio, baseado no trabalho da comunidade (Afterglow/mansoor0x).

## Observações

- **PS4:** navegadores de firmwares recentes abrem o site por HTTPS (GitHub
  Pages) normalmente.
- **PS3:** o navegador do PS3 é muito antigo e costuma **não** abrir GitHub Pages
  (HTTPS moderno). Para o PS3, continue usando o método que já funcionava
  (servidor local na rede ou redirecionamento de DNS por HTTP). O antigo arquivo
  `CNAME` (`ps3.com`) foi preservado como `ps3/CNAME.txt` só para referência.
