#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#endif
#include "ffmpeg.h"
#ifdef _WIN32
#include <QtGui/private/qzipreader_p.h>
#include <thread>
#endif

namespace {

// Kept when the launcher is replaced by a newer one.
QString OwnFolder() { return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + "/openshores-hook-launcher"; }

} // namespace

QString FfmpegPath()
{
	const QString found = QStandardPaths::findExecutable("ffmpeg");
#ifdef _WIN32
	if(found.isEmpty() && QFileInfo(OwnFolder() + "/ffmpeg.exe").isFile())
		return OwnFolder() + "/ffmpeg.exe";
#endif
	return found;
}

#ifndef _WIN32

bool AskForFfmpeg(QWidget*) { return false; }

#else

// A numbered release, which stays there. The checksum is the one that GitHub gives for it.
const FfmpegSource kFfmpegSource = { "https://github.com/GyanD/codexffmpeg/releases/download/9.1/ffmpeg-9.1-essentials_build.zip", 119467219,
		"b9bbbb3acece000cbeec994f856649354e52c773807841e78908374b24d658fd" };

namespace {

struct Handle
{
	HINTERNET h;
	~Handle() { if(h) WinHttpCloseHandle(h); }
	operator HINTERNET() const { return h; }
};

bool Download(const FfmpegSource& from, QFile& to, const std::atomic<bool>& stop, std::atomic<qint64>& got, QString* error)
{
	const auto failed = [error] {
		const DWORD code = GetLastError();
		*error = QString("the download failed (Windows' error %1). Is there a connection to the internet?").arg(code);
		return false; };
	const QUrl url(from.url);
	const std::wstring host = url.host().toStdWString(), path = url.path(QUrl::FullyEncoded).toStdWString();
	// Automatic proxy: from Windows 8.1 on.
	Handle session{ WinHttpOpen(L"OpenShores-Hook-Launcher", 4, 0, 0, 0) };
	if(!session)
		session.h = WinHttpOpen(L"OpenShores-Hook-Launcher", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, 0, 0, 0);
	if(!session)
		return failed();
	WinHttpSetTimeouts(session, 15000, 15000, 30000, 30000);
	const Handle server{ WinHttpConnect(session, host.c_str(), INTERNET_DEFAULT_HTTPS_PORT, 0) };
	if(!server)
		return failed();
	const Handle request{ WinHttpOpenRequest(server, L"GET", path.c_str(), 0, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) };
	if(!request || !WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request, 0))
		return failed();
	DWORD status = 0, length = sizeof status;
	if(!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX))
		return failed();
	if(status != 200)
	{
		*error = QString("the site answered with error %1").arg(status);
		return false;
	}
	QCryptographicHash hash(QCryptographicHash::Sha256);
	QByteArray part(1 << 16, 0);
	for(;;)
	{
		DWORD n = 0;
		if(stop)
			return false;
		if(!WinHttpReadData(request, part.data(), DWORD(part.size()), &n))
			return failed();
		if(!n)
			break;
		got += n;
		if(got > from.size)
			break;
		hash.addData(part.constData(), int(n));
		if(to.write(part.constData(), n) != qint64(n))
		{
			*error = "it couldn't be written: " + to.errorString();
			return false;
		}
	}
	if(got == from.size && hash.result().toHex() == from.sha256)
		return true;
	*error = got < from.size ? "the download stopped too early" : "what came isn't the file that was expected, so it was thrown away";
	return false;
}

} // namespace

bool FetchFfmpeg(const FfmpegSource& from, const QString& folder, const std::atomic<bool>& stop, std::atomic<qint64>& got, QString* error)
{
	QDir().mkpath(folder);
	QTemporaryFile zip(folder + "/ffmpeg-XXXXXX.zip");		// Gone afterwards, however it ends.
	if(!zip.open())
	{
		*error = "it couldn't be written: " + zip.errorString();
		return false;
	}
	if(!Download(from, zip, stop, got, error) || stop)
		return false;
	zip.seek(0);
	QByteArray program, licence;
	{
		QZipReader reader(&zip);
		for(const QZipReader::FileInfo& f : reader.fileInfoList())
			if(f.isFile && f.filePath.endsWith("/bin/ffmpeg.exe"))
				program = reader.fileData(f.filePath);
			else if(f.isFile && f.filePath.endsWith("/LICENSE"))
				licence = reader.fileData(f.filePath);
	}
	if(!program.startsWith("MZ"))
	{
		*error = "the zip couldn't be unpacked";
		return false;
	}
	QSaveFile terms(folder + "/ffmpeg-LICENSE.txt"), out(folder + "/ffmpeg.exe");
	if(terms.open(QIODevice::WriteOnly) && terms.write(licence) == licence.size())
		terms.commit();
	if(stop)
		return false;
	if(out.open(QIODevice::WriteOnly) && out.write(program) == program.size() && out.commit())
		return true;
	*error = "it couldn't be written: " + out.errorString();
	return false;
}

bool AskForFfmpeg(QWidget* parent)
{
	const QString title = "Videos need ffmpeg";
	if(QMessageBox::question(parent, title, QString("To show videos on buildings, this launcher needs ffmpeg, a free program that isn't on this computer yet.\n\n"
			"Download it now? It's %1 MB, from github.com/GyanD/codexffmpeg, which ffmpeg.org links to. It goes in the launcher's own folder:\n%2\n\n"
			"Pictures and GIFs work without it.").arg(kFfmpegSource.size / 1000000).arg(QDir::toNativeSeparators(OwnFolder())),
			QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
		return false;
	std::atomic<bool> stop{ false }, done{ false };
	std::atomic<qint64> got{ 0 };
	bool ok = false;
	QString error;
	std::thread work([&] {
		ok = FetchFfmpeg(kFfmpegSource, OwnFolder(), stop, got, &error);
		done = true; });
	QProgressDialog progress("Downloading ffmpeg…", "Cancel", 0, int(kFfmpegSource.size / 1000), parent);
	progress.setWindowTitle(title);
	progress.setWindowModality(Qt::WindowModal);
	progress.setMinimumDuration(0);
	progress.setAutoClose(false);
	progress.setAutoReset(false);
	progress.setValue(0);
	QEventLoop loop;
	QTimer timer;
	QObject::connect(&progress, &QProgressDialog::canceled, [&] { stop = true; });
	QObject::connect(&timer, &QTimer::timeout, [&] {
		if(done)
			return loop.quit();
		if(stop)
			return;
		progress.setValue(int(got / 1000));
		progress.setLabelText(got >= kFfmpegSource.size ? QString("Unpacking ffmpeg…")
				: QString("Downloading ffmpeg… %1 of %2 MB").arg(got / 1000000).arg(kFfmpegSource.size / 1000000)); });
	timer.start(100);
	loop.exec();
	work.join();
	progress.close();
	if(!ok && !stop)
		QMessageBox::warning(parent, title, "ffmpeg isn't there yet: " + error + ".\n\nYou can try again with the button in \"Pictures and videos…\", or get ffmpeg.exe from ffmpeg.org "
				"yourself and put it beside this launcher.");
	return ok;
}

#endif
