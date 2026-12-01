#pragma once
#include <QString>

// Archivo > Instalar driver (Windows): lo que PowerShell ejecuta como administrador.
namespace driverinstall {

struct Source {
    QString path;    // en la carpeta de la app, que el usuario puede escribir
    QString sha256;  // el de esta version (hex)
};

// La orden para powershell -Command. El script y el INF se leen una sola vez, a memoria, ya como administrador; si
// alguno no es el de esta version, no se ejecuta nada. Esos mismos bytes se escriben en una carpeta que nace ya
// cerrada a todos menos a los administradores y SYSTEM, y se ejecuta esa copia: cambiar los originales despues de
// comprobarlos (con el aviso o el permiso de administrador en pantalla) no sirve de nada. Sin comillas dobles: va
// entre ellas en la linea de ordenes.
QString command(const Source &script, const Source &inf);

}  // namespace driverinstall
