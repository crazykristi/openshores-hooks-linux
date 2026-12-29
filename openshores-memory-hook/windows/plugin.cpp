// The way into the game on Windows: Qt loads this when it starts (QT_QPA_GENERIC_PLUGINS=openshoreshooks), and this loads the
// hooks named in OPENSHORES_HOOKS, their files with ";" between them. What can't be loaded is in hooks.log, with the reason.
#include <windows.h>
#include <QtCore>
#include <QtGui/QGenericPlugin>

static void Log(const QString& text)
{
	const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/openshores-hook-launcher";
	QDir().mkpath(dir);
	QFile f(dir + "/hooks.log");
	if(f.open(QIODevice::Append))
		f.write(QString("%1 [%2] %3\r\n").arg(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")).arg(GetCurrentProcessId()).arg(text).toUtf8());
}

class OpenShoresHooks : public QGenericPlugin
{
	Q_OBJECT
	Q_PLUGIN_METADATA(IID QGenericPluginFactoryInterface_iid FILE "plugin.json")

public:
	QObject* create(const QString&, const QString&) override
	{
		if(QFileInfo(QCoreApplication::applicationFilePath()).fileName().compare("OpenShores.exe", Qt::CaseInsensitive))
			return 0;
		SetErrorMode(SetErrorMode(0) | SEM_FAILCRITICALERRORS);		// No window of Windows' own for each that fails.
		for(const QString& file : qEnvironmentVariable("OPENSHORES_HOOKS").split(';', Qt::SkipEmptyParts))
		{
			if(LoadLibraryW(reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(file).utf16())))
				Log("loaded: " + QFileInfo(file).fileName());
			else
				Log("NOT loaded: " + file + ": " + qt_error_string(int(GetLastError())));
		}
		return 0;
	}
};

#include "plugin.moc"
