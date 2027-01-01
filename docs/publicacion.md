# Publicación de compilaciones

La carpeta del hosting sigue siendo `salas` aunque la plataforma se llame
Servicios de Radio Talk: las versiones ya instaladas consultan esa ruta para
actualizarse, así que no se cambia.

Las compilaciones de desarrollo **no** se publican desde GitHub Actions. El flujo es:

1. Actions compila y deja el instalador como artefacto del run (`instalador`).
2. Se descarga el artefacto, se comprueba su `sha256` y se sube por FTPS al hosting:
   `ftp://serviciosderadio.com/public_html/software/updates/salas/dev/`
3. Junto al `.exe` se suben `version.txt` y `latest.json` con versión, tamaño y `sha256`.
4. Se verifica descargando por HTTPS el fichero completo y comparando el `sha256`.

Motivo: el repositorio no guarda la clave FTP del hosting. El canal estable
(`/software/updates/salas/stable/`) solo se toca cuando la versión lo pida.
