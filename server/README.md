# Instalar y arrancar el servidor

Estas instrucciones son para Raspberry Pi OS. El servidor controla los GPIO y
acepta conexiones WebSocket en el puerto `8765`; el cliente web debe servirse
por separado.

## Instalar y probar

Clona o copia el repositorio en la Raspberry. Por ejemplo, si tienes acceso SSH
al repositorio:

```sh
git clone git@github.com:nihillo/belen-rpi.git ~/belen-rpi
```

Instala las herramientas y bibliotecas de compilación, y compila la versión
para la Raspberry (no uses el objetivo `mock`, que simula los GPIO):

```sh
sudo apt update
sudo apt install -y g++ make libboost-dev liblgpio-dev
cd ~/belen-rpi
make -C server
```

Para probarlo en primer plano:

```sh
./server/server
```

Detén la prueba con `Ctrl+C`. El servidor debe poder acceder a los dispositivos
GPIO; en Raspberry Pi OS, comprueba los permisos de `/dev/gpiochip*` y, si
corresponde, añade el usuario a su grupo (habitualmente `gpio`). Cierra la
sesión y vuelve a entrar para aplicar cambios de grupos.

## Arrancar automáticamente al iniciar

Crea una unidad de `systemd`:

```sh
sudo nano /etc/systemd/system/belen-rpi.service
```

Pega esta configuración y sustituye `USUARIO` por tu nombre de usuario de
Linux:

```ini
[Unit]
Description=Servidor de control del Belen
After=network.target

[Service]
Type=simple
User=USUARIO
SupplementaryGroups=gpio
WorkingDirectory=/home/USUARIO/belen-rpi/server
ExecStart=/home/USUARIO/belen-rpi/server/server
Restart=on-failure
RestartSec=3

[Install]
WantedBy=multi-user.target
```

Si tu sistema no tiene el grupo `gpio`, quita `SupplementaryGroups=gpio` y
asegúrate de que el usuario configurado tenga acceso a los GPIO por otro medio.
No ejecutes el servidor como `root`.

Activa e inicia el servicio:

```sh
sudo systemctl daemon-reload
sudo systemctl enable --now belen-rpi.service
```

Consulta su estado y los registros con:

```sh
sudo systemctl status belen-rpi.service
sudo journalctl -u belen-rpi.service -f
```

Después de actualizar el código, recompila y reinicia el servicio:

```sh
cd ~/belen-rpi
make -C server
sudo systemctl restart belen-rpi.service
```

## Permiso para apagar la Raspberry Pi

El servidor solicita el apagado mediante `sudo -n /usr/bin/systemctl poweroff`.
Concede a la cuenta indicada en `User=` permiso sin contraseña únicamente para
ese comando. No ejecutes el servidor como `root`.

Abre un archivo sudoers con validación:

```sh
sudo visudo -f /etc/sudoers.d/belen-rpi-poweroff
```

Añade una línea sustituyendo `USUARIO` por el mismo usuario de la unidad:

```text
USUARIO ALL=(root) NOPASSWD: /usr/bin/systemctl poweroff
```

Comprueba que sudo acepta la regla sin ejecutar el apagado:

```sh
sudo -u USUARIO sudo -n -l /usr/bin/systemctl poweroff
```

Si el sistema no tiene `systemctl` en `/usr/bin/systemctl`, comprueba su ruta
con `command -v systemctl` y usa esa misma ruta tanto en la regla como en
`server.cpp`; después vuelve a compilar y reiniciar el servicio.
