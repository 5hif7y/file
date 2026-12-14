# Lecciones de porteo: file / libmagic 5.47 → CMake + MSVC nativo

Notas del port de `file`/libmagic a un build CMake que compila con gcc/clang en
Linux y con MSVC x64 nativo en Windows (sin Cygwin/MSYS). Pensado como insumo
para un capítulo de la guía de porteo.

**Resultado:** la suite de upstream (86 pares `tests/*.testfile` contra `*.result`)
corre desde `ctest` y pasa 86/86 en gcc 16 (glibc, estático y compartido),
clang 23, gcc 15 sobre musl (Alpine) y MSVC 19.51 x64 (estático y DLL).

---

## 1. Punto de partida: qué trae upstream

Antes de escribir shims conviene ver qué resolvió ya upstream. libmagic llega
bastante preparado:

* **`AC_REPLACE_FUNCS`**: upstream incluye en `src/` reemplazos propios para
  `getopt_long`, `asprintf`, `vasprintf`, `strlcpy`, `strlcat`, `getline`,
  `ctime_r`, `asctime_r`, `localtime_r`, `gmtime_r`, `pread`, `strcasestr`,
  `fmtcheck` y `dprintf`. En CMake se replica con `check_function_exists()` y,
  si falta la función, se agrega `src/<nombre>.c`. En MSVC faltan las 14; en
  glibc sólo `fmtcheck`.
* **Código `#ifdef WIN32`** heredado del soporte MinGW: `magic.c` busca
  `magic.mgc` junto al `.exe`/`.dll` (`GetModuleFileNameA` + shlwapi),
  `fsmagic.c` usa `CreateFile` cuando `stat` falla y `cdf_time.c` y `fmtcheck.c`
  tienen sus ramas. **Trampa:** usan `WIN32`, no `_WIN32`. MSVC sólo define
  `_WIN32`, así que hay que pasar `-DWIN32` o todo ese código queda afuera
  sin avisar (por ejemplo `file.h` incluiría `<sys/param.h>`).
* **`mmap`** sólo se usa con `-DQUICK`. Sin definirlo, la base se lee con `read()`.

Lección: leer `configure.ac` (`AC_CHECK_HEADERS`, `AC_CHECK_FUNCS`,
`AC_REPLACE_FUNCS`, `AC_FUNC_FORK`) da la lista exacta de supuestos POSIX y de
macros `HAVE_*` que el código consulta. `cmake/config.h.cmake` es esa lista
pasada a `#cmakedefine`.

## 2. Qué asumía POSIX y cómo se resolvió en Windows

| Supuesto POSIX | Dónde | Solución en MSVC |
|---|---|---|
| `<regex.h>` (POSIX ERE: `regcomp`/`regexec` con `REG_EXTENDED`, `REG_ICASE`, `REG_NEWLINE`, `REG_NOSUB`, `REG_STARTEND`) | `file.h` (`typedef regex_t file_regex_t`), `funcs.c`, `softmagic.c`, `apprentice.c` | regex de musl 1.2.5 (derivado de TRE) vendorizado en `third_party/musl-regex`, con semántica de bytes en locale C; PCRE2 queda como opción (`FILE_REGEX=pcre2`). Ver la sección siguiente |
| `<unistd.h>` | casi todos los `.c` | `win32/unistd.h` mínimo: `io.h`/`process.h`, `STDIN_FILENO`, `R_OK`, `getopt` declarado, `pipe` → `_pipe` |
| `getopt`/`getopt_long` | `file.c`, `tests/test.c` | `src/getopt_long.c` de upstream (define `getopt` también, con `REPLACE_GETOPT`) |
| `ssize_t`, `S_ISREG`/`S_ISDIR`/…, `strcasecmp`, `setenv`, `tzset` | varios | `win32/compat.h`, forzado con `/FI` |
| `<dirent.h>` (`opendir`/`readdir`) | `apprentice.c` (`file -C -m dir`, cargar un directorio de magia) | `win32/dirent.h` sobre `FindFirstFileA`. El orden no importa porque apprentice ordena los nombres con `qsort` |
| `lstat`/`readlink`/`S_IFLNK` | `fsmagic.c` | `win32/posix.c` sobre reparse points: symlinks NT, junctions y symlinks de WSL; ver §3b |
| `fork`/`vfork`/`posix_spawnp`/`pipe`/`waitpid`/`sigaction(SIGPIPE)` | `compress.c` (descompresores externos) | `win32/spawn.c` con `CreateProcess`; ver §3 y §3a |
| `mmap` | `apprentice.c` con `QUICK` | no definir `QUICK` |
| `DllMain` en `magic.c` | build estático | definir `BUILD_AS_WINDOWS_STATIC_LIBARAY` (sic, el typo es de upstream) cuando libmagic es estática |
| visibilidad de símbolos (`file_public` = `__declspec(dllexport)`) | `file.h` | `magic.h` declara la API **sin** `dllexport` y MSVC rechaza el cambio de linkage (C2375). Se apaga `HAVE_VISIBILITY` en Windows y se exporta con un `.def` generado desde `magic.h.in` |

Detalle del check de headers: `check_include_file(unistd.h)` da falso en MSVC
porque el check no ve `win32/` en el include path. Hay que forzar
`HAVE_UNISTD_H=1`. Si no, los `#ifdef HAVE_UNISTD_H` no incluyen el shim y
faltan `R_OK`/`STDIN_FILENO`.

### Regex: PCRE2 frente al regex de musl, medidos

El primer port usó el wrapper POSIX de `pcre2` (vcpkg). Pasaba los 86 tests,
así que parecía suficiente. Después se compararon las dos opciones con un
arnés que no depende de los tests:

1. Se extraen de `magic.mgc` las **367 regex reales** (un programa chico que
   enlaza libmagic, recorre `ms->mlist` y vuelca las entradas `FILE_REGEX`
   con su flag `/c`).
2. Cada una se compila como lo hace `softmagic.c`
   (`REG_EXTENDED|REG_NEWLINE[|REG_ICASE]`) y se corre sobre los primeros
   8 KB de 760 archivos: los tests, `src/`, `Magdir`, scripts de `/usr/bin` y
   `/etc`. Son 278.920 casos.
3. La referencia es glibc, la plataforma de upstream. Se compara
   *match/no match* y offsets.

Resultados:

* **PCRE2**: 25 regex dan otro resultado en 8.789 casos. Hay dos causas.
  * Alternación *leftmost-first* en vez de *leftmost-longest*: `a|ab` sobre
    `ab` da `0:1`.
  * Con `REG_NEWLINE`, POSIX dice que `[^x]` no matchea `\n`, y PCRE2 lo
    ignora. Las regex de `Magdir` que cuentan campos (`^([^\t]+\t){11}`, SAM
    en `bioinformatics`) cruzan líneas.

  La diferencia llega a la salida: un SAM de 11 columnas sin campos opcionales
  es `ASCII text` para upstream y `Sequence Alignment/Map (SAM)` con PCRE2
  (`tests/port/sam-11-columns.sam`).
* **musl/TRE tal cual, en Linux**: falla en todo archivo binario. Usa
  `mbtowc()`, y en el locale C de glibc `mbtowc()` **rechaza** los bytes
  ≥ 0x80, así que `regexec` devuelve *no match*. En musl no pasa, porque su
  locale C mapea esos bytes a 0xDF80+b. En MSVC pasa otra cosa: `iswalpha(0xE9)`
  es verdadero en locale C (tabla Latin-1). Conclusión: el regex vendorizado
  no puede depender del `ctype`/`wchar` del sistema.
* **musl/TRE con semántica de bytes** (`tre.h`: un byte es un carácter 0..255
  y las clases son las ASCII del locale C, que es lo que hace el regex de
  glibc en locales de un byte): **idéntico a glibc en los 278.920 casos**, en
  Linux y en Windows. Sólo difiere en extensiones GNU que POSIX no define y
  que `Magdir` no usa (`x{,3}`, `\d`, backreferences en ERE).

Y un bug de porte encontrado en el camino: TRE alinea sus buffers internos
con `ALIGN(ptr, long)` y reserva padding con `sizeof(long)`. En LP64 `long`
mide lo mismo que un puntero; en **Win64 (LLP64) mide 4 bytes**. Los
buffers guardan punteros, así que quedaban desalineados y el padding no
alcanzaba. MSVC lo avisó como C4311 (truncamiento puntero→`long`). Se alinea
a `sizeof(void *)`.

Costo: TRE es un poco más lento que PCRE2 (`file` sobre los 760 archivos:
2,6 s contra 2,45 s en Windows). A cambio, el `file.exe` estático pesa 474 KB
en vez de 750 KB, no hay dependencia externa y la semántica es la de
upstream. Por eso TRE es el default (`FILE_REGEX=auto` → `system` si hay
`<regex.h>`, si no `bundled`) y PCRE2 queda como feature opcional de vcpkg.
`tests/port/regex_posix.c` fija la semántica: con `FILE_REGEX=pcre2` el test
se registra con `WILL_FAIL`, como recordatorio.

## 3. Descompresión sin `fork`

En `compress.c`, `file_zmagic()` (lo que hace `-z`) entero estaba bajo
`#if HAVE_FORK`, aunque zlib, bzip2, xz y zstd descomprimen **en el mismo
proceso**: `uncompressbuf()` llama al descompresor integrado antes de
cualquier `fork`. Sin `fork`, se perdía `-z` por completo.

Cambio mínimo (`FILE_ZMAGIC_NOFORK`, definido por CMake cuando no hay `fork`):

* `file.h` define `HAVE_ZMAGIC` si hay `HAVE_FORK` o `FILE_ZMAGIC_NOFORK`, y
  `funcs.c`/`compress.c` usan `HAVE_ZMAGIC` en lugar de `HAVE_FORK` para
  compilar `file_zmagic`;
* lo que es sólo de procesos (`sigaction(SIGPIPE)`, `closefd`, `handledesc`,
  `writechild`, `filter_error`, la mitad externa de `uncompressbuf`) queda bajo
  `HAVE_FORK`;
* sin fork y fuera de Windows, un formato que necesita un descompresor externo
  (lzip, lrzip, compress…) devuelve `External decompressor ... is not
  supported on this platform`. En Windows lo corre `win32/spawn.c` (§3a).

Se validó también en Linux forzando `-DHAVE_FORK=0 -DHAVE_POSIX_SPAWNP=0`
(86/86, y `-z` funciona con gz/xz/bz2/zst).

### 3a. Descompresores externos con `CreateProcess`

`uncompressbuf()` en POSIX hace cuatro cosas, y cada una tiene su equivalente:

| POSIX | Windows (`win32/spawn.c`) |
|---|---|
| `pipe` con `O_CLOEXEC` (un hijo lanzado por *otro* hilo no debe heredar nuestros pipes, si no el decompresor nunca ve EPIPE) | `CreatePipe` heredable, `SetHandleInformation` para que nuestro extremo no lo sea, y `PROC_THREAD_ATTRIBUTE_HANDLE_LIST`: el hijo hereda **sólo** sus tres handles estándar |
| `posix_spawnp`/`execvp` (busca en `PATH`) | búsqueda propia en `PATH` (+ `.exe`). `CreateProcess` y `SearchPath` buscan **primero en el directorio actual**: un `gzip.exe` al lado del archivo examinado se ejecutaría. Se arma la línea de comandos con las reglas de comillas del CRT de Microsoft |
| stdin = el archivo (`dup2` del fd, `lseek` a 0) | `DuplicateHandle` heredable de `_get_osfhandle(fd)` tras `_lseek` |
| stdin = buffer (`magic_buffer`, sin fd): un segundo `fork` escribe mientras el padre lee, para que los dos pipes no se llenen | un hilo escritor |
| leer stdout y después stderr | stdout en el hilo principal y stderr en otro hilo (si el hijo llena stderr mientras leemos stdout, se bloquearía) |
| al llegar a `bytes_max`, cerrar stdout: el hijo muere por SIGPIPE | cerrar el handle: el `WriteFile` del hijo falla (`ERROR_NO_DATA`) y termina. Si no termina en 5 s, `TerminateProcess` |
| `waitpid` | `WaitForSingleObject` sobre el proceso, y después sobre los hilos |

Se mantiene la semántica de upstream: si el hijo escribió algo en stderr y
la salida no llenó el buffer, es un error y `filter_error()` lo resume. En
el camino hay un bug de upstream: le pasa a `filter_error()` la longitud de
stdout (casi siempre 0) en lugar de la de stderr, así que en Linux el error
queda vacío (`ERROR:[lz4: ]`). La versión de Windows usa la longitud correcta.

Otra rareza de upstream que se conserva: `.Z` aparece **dos veces** en la
tabla `compr[]` (`gzip -cd` y `uncompress -c`) y el bucle de `file_zmagic()`
no corta tras el primer éxito. Con los dos instalados, Linux imprime el
resultado dos veces. Si falta `uncompress`, Linux agrega
`ERROR:[uncompress: Wait failed, No child processes]` y Windows agrega
``ERROR:[uncompress: Cannot run `uncompress', not found in PATH]``.

Los tests `tests/port/` (`port_zmagic_external_file` y
`port_zmagic_external_buffer`) cubren los dos caminos de stdin con un `.Z`
de 34 KB (más grande que un buffer de pipe) y pasan en Linux y en Windows.
Para generar el `.Z` sin `compress(1)` alcanza un LZW de ~40 líneas en
Python. Hay un detalle: al crecer el ancho de código, `compress` rellena el
grupo de 8 códigos en curso.

### 3b. Symlinks: reparse points

En Windows no hay `S_IFLNK`: un link es un *reparse point* con una etiqueta.
`win32/posix.c` reconoce:

* `IO_REPARSE_TAG_SYMLINK` (`mklink`, `mklink /D`; crearlos pide privilegio o
  modo desarrollador);
* `IO_REPARSE_TAG_MOUNT_POINT` (junctions, `mklink /J`, sin privilegios);
* `IO_REPARSE_TAG_LX_SYMLINK`: lo que crea `ln -s` de **WSL** sobre NTFS.
  Windows no puede abrirlos: `CreateFile` falla. El destino es una ruta POSIX
  en UTF-8;
* `IO_REPARSE_TAG_AF_UNIX` → `S_IFSOCK`.

Otras etiquetas (placeholders de OneDrive, dedup, alias de apps) son
archivos para el usuario y van a `stat()`.

* `lstat`: `GetFileAttributes` + `FindFirstFile`. `dwReserved0` trae la
  etiqueta sin seguir el link.
* `readlink`: `DeviceIoControl(FSCTL_GET_REPARSE_POINT)` con
  `FILE_FLAG_OPEN_REPARSE_POINT`. `REPARSE_DATA_BUFFER` está en `ntifs.h` (del
  DDK) y hay que declararlo a mano. Se devuelve el *PrintName*, que es lo que
  el usuario le dio a `mklink`; si no hay, el *SubstituteName* sin el
  prefijo `\??\`.
* `stat` y `open` que siguen también los links de WSL (hasta 40 saltos, con
  `ELOOP`). Los destinos `/mnt/<letra>/...` se traducen a `<letra>:/...`.
  Son macros *function-like* en `compat.h` (`#define stat(p, s)`), así que
  `struct stat` queda intacto; `open` es variádica (`#define open(...)`).
* `fsmagic.c` usa en Windows la misma rama que Linux para detectar un link
  roto: `stat()` del propio link, en vez de reconstruir la ruta del destino.
  En Windows el destino puede ser `C:\x`, `..\x` o una ruta POSIX, y el
  `*buf == '/'` de upstream no sirve.

Así `-h`/`-L` y `-i` (`inode/symlink`) se comportan como en Linux, incluso
con links rotos y bucles.

## 4. `magic.mgc` con el propio `file -C`

Igual que `magic/Makefile.am`: copiar `magic/Header`, `magic/Localstuff` y
`magic/Magdir/*` a un directorio `magic/` dentro del build y correr
`$<TARGET_FILE:file> -C -m magic` con `WORKING_DIRECTORY` en el build
(`file -C` escribe `<dir>.mgc` en el directorio actual). `add_custom_command`
depende del target `file` y de los fragmentos. En Windows además se copia el
`.mgc` junto a `file.exe`, que es donde lo busca `magic.c`.

Cross-compilación (pendiente): habría que usar un `file` del host. Autotools
exige que su versión coincida.

## 5. Tests con ctest

Se reproduce la regla `check-local` de `tests/Makefile.am`: por cada
`X.testfile`, si existen `X*.magic` se usan como base (unidos con `:` o `;`
según la plataforma); si no, `magic.mgc`. Siempre se pasa `-e`, más el
contenido de `X.flags` si existe. Se ejecuta el `test.c` de upstream con
`TZ=UTC` y `MAGIC=...`. Ojo: en `set_tests_properties(ENVIRONMENT ...)` el `;`
separa variables, así que el separador de rutas de Windows hay que escaparlo
(`\;`).

## 6. Bugs encontrados en el camino

1. **`core.autocrlf=true` rompe la base y los tests.** Git for Windows convirtió
   `magic/Magdir/*` y `tests/*.result` a CRLF. Con eso `file -C` emite
   `Warning: offset '' invalid` en cada línea y falla el build de `magic.mgc`.
   Solución: `.gitattributes` con `magic/** -text` y `tests/** -text`.
   Lección general: en un port a Windows, **cualquier dato de test o fuente de
   datos versionado necesita `-text`**. Los `.testfile` binarios también pueden
   corromperse si Git los toma como texto.
2. **Regresión de upstream en el snapshot del fork.** Con la base `e024665c`
   (upstream `0a21e4bd`, "Always initialize bb in msetoffset()") fallaban 62 de
   86 tests **también en Linux**: el `memset(bb, 0, ...)` dentro de
   `msetoffset()` borraba el buffer de las continuaciones relativas, y las reglas
   `>>` leían ceros (con `file -d` se ve `bb=[(nil),0,0]`). Upstream lo corrigió en
   `fbac7e72` ("initialize bb only on startup"); se hizo el backport. Lección:
   **correr los tests en la plataforma conocida (Linux) antes de culpar al port.**
3. **`magic.mgc` no es idéntico byte a byte entre glibc y MSVC.** `apprentice_sort()`
   devuelve 0 para entradas DER de igual fuerza y `qsort` no es estable: glibc
   (merge sort) y la CRT de MSVC las dejan en distinto orden. No cambia resultados,
   pero hay que saberlo si se comparan hashes de la base entre plataformas.
4. **C2375 "redefinition; different linkage"** al construir la DLL, en dos
   frentes: `getline.c` define `file_public` (dllexport) contra una declaración
   sin atributo en `file.h`, y lo mismo pasa con `magic_*` contra `magic.h`. Se
   resolvió apagando `HAVE_VISIBILITY` en Windows, exportando con `.def` y
   compilando los reemplazos en una librería estática aparte (`file_compat`) con
   `FILE_COMPAT_NO_VISIBILITY`. Así `file.exe` y `test.exe` tienen `getopt_long`
   aunque libmagic sea DLL y sólo exporte `magic_*`.
5. **`with very long lines (532u)` en Windows de 64 bits.** `file.h` define
   `SIZE_T_FORMAT` como `PRIu64` en `_WIN32`, pero el código lo usa como
   modificador de longitud y le agrega la conversión: `"%" SIZE_T_FORMAT "u"`
   queda `%lluu`. Lo mismo pasaba con `INT64_T_FORMAT` (`PRIi64` + `"x"`). Con
   MSVC 2015 o posterior se usan `z`, `ll` y `j`, como en el resto de las
   plataformas. Lección: **un macro de formato que termina en letra de
   conversión no es intercambiable con uno de longitud**, aunque compile sin
   avisos.
6. **Tabs sin escapar.** `file.c` llama a `setlocale(LC_CTYPE, "")`, y con una
   página de códigos de Windows `isprint('\t')` de MSVC da verdadero (también
   para 0x80-0xff). `file_getbuffer()` no tiene `wcwidth` en Windows, así que
   cae al `isprint` de un byte y copiaba las tabs tal cual en vez de `\011`.
   glibc da falso para esos bytes en cualquier locale, y la salida de upstream
   cuenta con eso. `win32/compat.h` reemplaza sólo `isprint` por el del
   locale C. Con los dos arreglos, `file` y `file -k` sobre 760 archivos dan
   exactamente la misma salida en Windows y en Linux. Los tests
   `port_output_escapes_tab` y `port_output_size_t_format` fallan sin ellos.

## 7. Pendientes

* `-z` sobre gzip/bzip2 muestra una descripción exterior rara (por ejemplo
  `unknown method ... 1974` para gzip). **Pasa igual en Linux con fork**: es de
  upstream en este snapshot y no se tocó. Revisar contra upstream actual.
* `file --version` en el build estático de Windows lista la misma ruta de
  `magic.mgc` dos veces (`_w32_get_magic_relative_to` se llama para el exe y
  para el "módulo" NULL). Cosmético, viene de upstream.
* Sincronizar con upstream (5.48): el fork se separó en feb-2026 y upstream ya
  tiene más correcciones en `softmagic.c` y `compress.c`.
* Cross-compilación (`file` del host para `-C`) y MinGW (no probado; upstream
  usa `libgnurx` ahí).
