#include "driver_install.h"

namespace driverinstall {

namespace {
// Texto literal de PowerShell. Tambien toma por comillas simples las tipograficas (U+2018 a U+201B): todas, dobladas
QString quoted(const QString &s) {
    QString out = QStringLiteral("'");
    for (const QChar c : s) {
        out += c;
        if (c == QLatin1Char('\'') || (c.unicode() >= 0x2018 && c.unicode() <= 0x201B)) out += c;
    }
    return out + QLatin1Char('\'');
}

QString file(const Source &s, const char *name) {
    return QStringLiteral("@(%1,%2,'%3')").arg(quoted(s.path), quoted(s.sha256), QLatin1String(name));
}
}  // namespace

QString command(const Source &script, const Source &inf) {
    // Los modulos, solo los de Windows: los del usuario (Documentos, o su PSModulePath) van antes y se cargan solos. Y
    // las carpetas de Windows, del sistema y no de variables de entorno, que el usuario puede cambiar.
    // El dueno de la carpeta, los administradores (O:BA): un dueno puede cambiar los permisos.
    const QString head = QStringLiteral(
        "$ErrorActionPreference='Stop';"
        "$env:PSModulePath=[IO.Path]::Combine([Environment]::SystemDirectory,'WindowsPowerShell\\v1.0\\Modules');"
        "$data=@{};");
    const QString files = QStringLiteral("foreach($f in @(") + file(script, "windows-driver.ps1") + QLatin1Char(',') +
                          file(inf, "fpvdesktopwifireceiver_winusb.inf") + QStringLiteral(")){");
    const QString check = QStringLiteral(
        "$b=[IO.File]::ReadAllBytes($f[0]);"
        "$h=[BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($b)).Replace('-','');"
        "if($h -ne $f[1]){throw ($f[0]+': no es el de esta version (SHA-256 '+$h+'), no se instala nada')};"
        "$data[$f[2]]=$b};");
    const QString copy = QStringLiteral(
        "$acl=New-Object Security.AccessControl.DirectorySecurity;"
        "$acl.SetSecurityDescriptorSddlForm('O:BAD:P(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)');"
        "$dir=[IO.Path]::Combine([Environment]::GetFolderPath('Windows'),'Temp','fpvdwr-'+[guid]::NewGuid().ToString('N'));"
        "[void][IO.Directory]::CreateDirectory($dir,$acl);"
        "try{foreach($n in $data.Keys){[IO.File]::WriteAllBytes([IO.Path]::Combine($dir,$n),$data[$n])};"
        "& ([IO.Path]::Combine($dir,'windows-driver.ps1')) -RemoveZadig -InfSha256 ");
    return head + files + check + copy + quoted(inf.sha256) + QStringLiteral("}finally{[IO.Directory]::Delete($dir,$true)}");
}

}  // namespace driverinstall
