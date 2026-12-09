# Arma la carpeta portátil del juego: port\dist\MedalOfHonor, con el lanzador, el juego, el motor, el renderizador y
# el runtime de Visual C++ de 32 bits (que no todos los Windows traen). Se copia a otro PC tal cual.
#
#   powershell -ExecutionPolicy Bypass -File port\tools\portable.ps1             # compila y arma
#   powershell -ExecutionPolicy Bypass -File port\tools\portable.ps1 -ConDisco   # y copia la imagen del disco de disc\
#   powershell -ExecutionPolicy Bypass -File port\tools\portable.ps1 -Zip        # y la comprime en port\dist\MedalOfHonor.zip
#
# La imagen del disco es la tuya (la del README de la raíz): sin -ConDisco, pon el .bin en la carpeta a mano, o elígelo
# desde el lanzador. Los dos PCs de una partida en red necesitan la misma carpeta (el mismo moh.exe y el mismo disco).
param(
    [switch]$ConDisco,
    [switch]$Zip,
    [switch]$SinCompilar
)
$ErrorActionPreference = 'Stop'

$port = Split-Path -Parent $PSScriptRoot
$repo = Split-Path -Parent $port
$bin = Join-Path $port 'target\i686-pc-windows-msvc\release'
$out = Join-Path $port 'dist\MedalOfHonor'

if (-not $SinCompilar) {
    Write-Host 'Compilando (release)...'
    Push-Location $port
    try {
        cargo build --release
        if ($LASTEXITCODE -ne 0) { throw "cargo build ha fallado ($LASTEXITCODE)" }
    } finally {
        Pop-Location
    }
}

# El runtime de Visual C++ (x86) de las Build Tools: Microsoft permite llevarlo junto al programa.
$vc = Get-ChildItem -Path "${env:ProgramFiles(x86)}\Microsoft Visual Studio", "$env:ProgramFiles\Microsoft Visual Studio" `
        -Recurse -Filter vcruntime140.dll -ErrorAction SilentlyContinue |
    Where-Object { $_.FullName -match '\\Redist\\MSVC\\[^\\]+\\x86\\Microsoft\.VC\d+\.CRT\\' } |
    Sort-Object FullName -Descending | Select-Object -First 1
if (-not $vc) { throw 'No encuentro vcruntime140.dll (x86) en el Redist de Visual Studio' }

New-Item -ItemType Directory -Force $out | Out-Null
$files = @(
    @{ From = Join-Path $bin 'moh.exe'; To = 'moh.exe' },
    @{ From = Join-Path $bin 'moh_engine.dll'; To = 'moh_engine.dll' },
    @{ From = Join-Path $bin 'moh_gfx.dll'; To = 'moh_gfx.dll' },
    @{ From = Join-Path $bin 'moh_launcher.exe'; To = 'Medal of Honor.exe' },
    @{ From = Join-Path $bin 'moh_relay.exe'; To = 'moh_relay.exe' },
    @{ From = Join-Path $bin 'moh_server.exe'; To = 'Servidor de Medal of Honor.exe' },
    @{ From = $vc.FullName; To = 'vcruntime140.dll' }
)
foreach ($f in $files) {
    if (-not (Test-Path $f.From)) { throw "Falta $($f.From)" }
    Copy-Item $f.From (Join-Path $out $f.To) -Force
}

if ($ConDisco) {
    $disc = Get-ChildItem (Join-Path $repo 'disc') -Filter *.bin | Sort-Object Name | Select-Object -First 1
    if (-not $disc) { throw 'No hay ningún .bin en disc\' }
    $dest = Join-Path $out $disc.Name
    if (-not (Test-Path $dest) -or (Get-Item $dest).Length -ne $disc.Length) {
        Write-Host "Copiando el disco ($([math]::Round($disc.Length / 1MB)) MB)..."
        Copy-Item $disc.FullName $dest -Force
    }
}

$leeme = @'
Medal of Honor (PS1), puerto nativo para Windows
================================================

Abre «Medal of Honor.exe»: es el lanzador. Elige las opciones y pulsa Jugar (también puedes abrir moh.exe).

El juego empieza con su menú:
- Campaña: el juego original, con sus menús. También para dos en este PC (el segundo, con el segundo mando o las
  teclas I J K L, N, M, H, U, Y).
- Jugar en red, como un juego de hoy, sin tocar el lanzador:
  - La lista de partidas: las que esperan en tu red o en tu VPN (Radmin, ZeroTier…), con la red por la que llegan,
    y las del servidor de partidas, si pones uno (su dirección, en la misma pantalla). Intro sobre una y entras.
  - Crear partida: directa (los demás la ven en su lista, o escriben una de las direcciones que enseña, cada una con
    su red: la de casa o la de la VPN) o en el servidor (con un código de cuatro letras). Escape la cancela.
  - Unirse con código o dirección: el código de una sala del servidor, o la IP del otro (192.168.1.20 o ip:puerto).
  Si el otro se va, el juego vuelve al menú. Lo elegido se guarda en red.ini.
  En los campos de texto se escribe sin más; Intro acepta y Escape vuelve atrás.

Lo mismo se puede hacer desde el lanzador, como antes:
- Crear partida en red: eres el jugador 1. Dale al otro la IP que enseña el lanzador y el puerto (7777).
  Por Internet, el otro usa tu IP pública y tienes que abrir el puerto, en TCP y UDP, en tu router.
  Si Windows pregunta si dejas pasar al juego por el cortafuegos, di que sí.
  Mientras esperas, el juego enseña tu IP. Cuando el otro se une, los dos pasáis a la sala de espera.
- Unirse a una partida en red: pon la IP y el puerto del que la ha creado.
  En tu misma red no hace falta la IP: el lanzador enseña las partidas que esperan en la red, y se entra con un clic.
- Por un servidor de partidas (marca la casilla, en crear o en unirse): no hay que abrir puertos ni pasarse la IP.
  Los dos ponéis la dirección del servidor. El que crea la partida le pone nombre y sale en la lista del servidor;
  los demás la ven en el lanzador y entran con un clic (o con el código de la sala, si es privada).
- Para tener tu propio servidor: abre «Servidor de Medal of Honor.exe», ponle nombre y dale a Encender. Abre el
  puerto del router solo (si el router lo permite) y te enseña la dirección que tienes que dar a los demás. Si
  Windows pregunta por el cortafuegos, di que sí (o usa el botón Permitir de la ventana).
- Rollback (al crear la partida, en pruebas): el juego no espera a los mandos del otro y corrige al llegar; los
  mandos responden antes, sobre todo por Internet.

La sala de espera (en red), en dos pantallas:
1. Uniformes, con las IP de los dos: cada uno elige su uniforme y su juego de armas (cada jugador lleva el suyo).
   Arriba y abajo eligen qué cambiar, izquierda y derecha lo cambian, y X o Start (Z o Intro) dice que estás listo.
2. Con los dos listos, el mapa: cada uno vota uno con las flechas y X (círculo quita el voto); el que crea la partida
   elige también el límite, debajo de los mapas. Si los votos no coinciden, sale uno de los dos a suertes.
Al acabar la partida se vuelve a la sala. En red, cada uno ve su vista a pantalla completa.

Para jugar en red, los dos tenéis que tener esta misma carpeta (el mismo juego y el mismo disco).

El disco: la imagen .bin del CD (MODE2/2352), en esta carpeta, o elígela en el lanzador.
La partida guardada va en tarjeta1.mcr y el registro en moh.log, aquí mismo.

Intro acepta y Escape vuelve atrás en todos los menús; jugando, los dos pausan, y en la pausa Intro elige y
Escape vuelve al juego. Teclas: flechas (cruceta), Retroceso (Select), Z (X), X (círculo), A (cuadrado), S (triángulo),
Q/W (L1/R1), 1/2 (L2/R2). Con «Ratón y teclado»: W A S D andar, el ratón apunta, clic izquierdo dispara,
derecho apunta, Espacio salta, C se agacha, E usa, R recarga, Q o la rueda cambian de arma, F2 lo quita.
Los mandos de Xbox y de PlayStation (DualShock 4 y DualSense) también valen. F12 guarda una captura. Para salir, cierra la ventana.
'@
Set-Content -Path (Join-Path $out 'LEEME.txt') -Value $leeme -Encoding utf8

if ($Zip) {
    $z = Join-Path $port 'dist\MedalOfHonor.zip'
    if (Test-Path $z) { Remove-Item $z -Force }
    Compress-Archive -Path $out -DestinationPath $z
    Write-Host "Comprimido en $z"
}

Write-Host "Carpeta portátil: $out"
Get-ChildItem $out | Format-Table Name, @{ n = 'MB'; e = { [math]::Round($_.Length / 1MB, 1) } } -AutoSize
