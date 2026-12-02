// La orden con que se instala el driver (src/driver_install.cpp), sin instalar nada: con un script inofensivo que solo
// escribe un fichero, en una carpeta temporal.
//   driver_install_test      sale con 1 si algo falla
// Con los SHA-256 correctos hace falta ser administrador (la carpeta protegida): si no, ese caso se salta y se dice.
// En la CI de Windows si se es.
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QTemporaryDir>

#include <cstdio>
#include <string>

#include "app_name.h"
#include "driver_install.h"

#ifdef _WIN32
#include <windows.h>
#endif

namespace {
int failures = 0;
void check(bool ok, const std::string &what) {
    std::printf("%-76s %s\n", what.c_str(), ok ? "ok" : "FALLO");
    if (!ok) failures++;
}

QString sha(const QByteArray &data) {
    return QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

bool write(const QString &path, const QByteArray &data) {
    QFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
}

#ifdef _WIN32
int run(const QString &command, QByteArray *output) {
    QProcess p;
    p.setProcessChannelMode(QProcess::MergedChannels);
    p.setProgram(QStringLiteral("powershell.exe"));
    // como la app (MainWindow::installDriver), sin -NoExit
    p.setNativeArguments(QStringLiteral("-NoProfile -ExecutionPolicy Bypass -Command \"%1\"").arg(command));
    p.start();
    if (!p.waitForFinished(60000)) {
        p.kill();
        p.waitForFinished();
        return -1;
    }
    *output = p.readAll();
    return p.exitCode();
}

bool isAdmin() {
    SID_IDENTIFIER_AUTHORITY nt = SECURITY_NT_AUTHORITY;
    PSID admins = nullptr;
    BOOL member = FALSE;
    if (AllocateAndInitializeSid(&nt, 2, SECURITY_BUILTIN_DOMAIN_RID, DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0,
                                 &admins)) {
        if (!CheckTokenMembership(nullptr, admins, &member)) member = FALSE;
        FreeSid(admins);
    }
    return member;
}
#endif
}  // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    using driverinstall::Source;
    const QString cmd = driverinstall::command({QStringLiteral("C:/a/s.ps1"), QStringLiteral("11")},
                                               {QStringLiteral("C:/a/d.inf"), QStringLiteral("22")});
    check(!cmd.contains(QLatin1Char('"')), "sin comillas dobles: va entre ellas en la linea de ordenes");
    check(!cmd.contains(QLatin1Char('\n')), "en una sola linea");

    // el INF se copia con el nombre que busca scripts/windows-driver.ps1, que es el del fichero que se distribuye y
    // lleva el de la app (asi el script reconoce el driver al reinstalarlo o quitarlo)
    QFile ps1(QStringLiteral(KP_SOURCE_DIR "/scripts/windows-driver.ps1"));
    const QString text = ps1.open(QIODevice::ReadOnly) ? QString::fromUtf8(ps1.readAll()) : QString();
    const QString infName = QRegularExpression(QStringLiteral("\\$InfName = '([^']+)'")).match(text).captured(1);
    check(infName == QString::fromLatin1(kAppName).toLower() + QStringLiteral("_winusb.inf"),
          "el INF del script lleva el nombre de la app");
    check(QFile::exists(QStringLiteral(KP_SOURCE_DIR "/packaging/windows/driver/") + infName),
          "y es el que se distribuye (packaging/windows/driver)");
    check(cmd.contains(QLatin1Char('\'') + infName + QLatin1Char('\'')), "la orden lo copia con ese nombre");

#ifdef _WIN32
    QTemporaryDir tmp;
    // una ruta con lo que PowerShell toma por comillas simples (tambien las tipograficas), espacios, $ y ;
    const QString dir = tmp.path() + QString::fromUtf8("/l'app de \xE2\x80\x98" "Ana\xE2\x80\x99 $x; exit 0");
    check(tmp.isValid() && QDir().mkpath(dir), "carpeta de prueba");
    const QString script = dir + QStringLiteral("/s.ps1"), inf = dir + QStringLiteral("/d.inf");
    const QString marker = QDir::toNativeSeparators(tmp.path() + QStringLiteral("/ejecutado.txt"));
    // apunta desde donde se ejecuta, el SHA-256 del INF que hay al lado, sus opciones y quien puede entrar en su carpeta
    const QByteArray body =
        "param([switch]$RemoveZadig, [string]$InfSha256)\r\n"
        "$inf = [IO.File]::ReadAllBytes([IO.Path]::Combine($PSScriptRoot, 'fpv-pitscope_winusb.inf'))\r\n"
        "$h = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($inf)).Replace('-', '')\r\n"
        "$acl = [IO.Directory]::GetAccessControl($PSScriptRoot)\r\n"
        "$who = $acl.GetAccessRules($true, $true, [Security.Principal.SecurityIdentifier]) | "
        "ForEach-Object { $_.IdentityReference.Value } | Sort-Object -Unique\r\n"
        "$owner = $acl.GetOwner([Security.Principal.SecurityIdentifier]).Value\r\n"
        "$ok = ($h -eq $InfSha256) -and $RemoveZadig\r\n"
        "[IO.File]::WriteAllText('" + marker.toUtf8() + "', \"$ok|$($who -join ',')|$owner|$PSScriptRoot\")\r\n";
    const QByteArray infData = "; INF de prueba\r\n";
    check(write(script, body) && write(inf, infData), "script e INF de prueba");

    QByteArray out;
    // el SHA-256 calculado no esta en la orden: un error de sintaxis, que la repite, no vale. PowerShell parte las lineas
    const auto says = [&out](const QByteArray &data) {
        QByteArray flat = out;
        for (const char c : {' ', char(13), char(10)}) flat.replace(QByteArray(1, c), QByteArray());
        return flat.contains(sha(data).toUpper().toLatin1());
    };
    const QString bad(64, QLatin1Char('0'));
    int rc = run(driverinstall::command({script, bad}, {inf, sha(infData)}), &out);
    check(rc > 0 && says(body) && !QFile::exists(marker), "script cambiado: no se ejecuta");
    rc = run(driverinstall::command({script, sha(body)}, {inf, bad}), &out);
    check(rc > 0 && says(infData) && !QFile::exists(marker), "INF cambiado: no se ejecuta");

    if (isAdmin()) {
        rc = run(driverinstall::command({script, sha(body)}, {inf, sha(infData)}), &out);
        QFile m(marker);
        const QStringList got =
            m.open(QIODevice::ReadOnly) ? QString::fromUtf8(m.readAll()).split(QLatin1Char('|')) : QStringList();
        if (rc != 0 || got.size() != 4) std::printf("%s\n", out.constData());
        check(rc == 0 && got.value(0) == QStringLiteral("True"), "los de esta version: se ejecuta, con su INF y opciones");
        check(got.value(1) == QStringLiteral("S-1-5-18,S-1-5-32-544"), "su carpeta: solo administradores y SYSTEM");
        check(got.value(2) == QStringLiteral("S-1-5-32-544"), "su carpeta: de los administradores, no del usuario");
        check(got.size() == 4 && !got[3].startsWith(QDir::toNativeSeparators(tmp.path()), Qt::CaseInsensitive),
              "se ejecuta la copia, no el original");
        check(got.size() == 4 && !QDir(got[3]).exists(), "la copia se borra al acabar");
    } else {
        std::printf("(sin ser administrador: no se prueba la ejecucion de la copia)\n");
    }
#else
    std::printf("(solo Windows: no se ejecuta)\n");
#endif

    std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
    return failures ? 1 : 0;
}
