// Downloads for real: a wrong checksum, a wrong address, stopped halfway, and right. ffmpegtest.exe FOLDER
#include "../src/ffmpeg.h"
#include <cstdio>
#include <thread>
int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	const QString in = app.arguments().value(1);
	FILE* out = fopen(qPrintable(in + "/result.txt"), "w");
	int bad = 0;
	const auto run = [&](const char* what, const FfmpegSource& s, const QString& name, int stopAfter, bool want) {
		std::atomic<bool> stop{ false };
		std::atomic<qint64> got{ 0 };
		QString error;
		std::thread later([&] { if(stopAfter) { while(got < stopAfter) QThread::msleep(5); stop = true; } });
		QElapsedTimer t;
		t.start();
		const bool ok = FetchFfmpeg(s, in + "/" + name, stop, got, &error);
		later.join();
		const QStringList left = QDir(in + "/" + name).entryList(QDir::Files);
		const bool good = ok == want && left.size() == (want ? 2 : 0);
		bad += !good;
		fprintf(out, "%s  %s: %lld bytes in %.1f s; '%s'; files: %s\n", good ? "ok  " : "BAD ", what, (long long)got.load(), t.elapsed() / 1000., qPrintable(error), qPrintable(left.join(", ")));
		fflush(out); };
	FfmpegSource s = kFfmpegSource;
	s.sha256[0] = '0';
	run("a wrong checksum", s, "wrong", 0, false);
	s = kFfmpegSource;
	s.url += "x";
	run("a wrong address", s, "gone", 0, false);
	run("stopped", kFfmpegSource, "stopped", 3000000, false);
	run("right", kFfmpegSource, "right", 0, true);
	QProcess p;
	p.start(in + "/right/ffmpeg.exe", { "-version" });
	p.waitForFinished(20000);
	const QByteArray says = p.readAll().split('\n')[0].trimmed();
	bad += !says.contains("ffmpeg version 9.1");
	fprintf(out, "it says: %s\n%d bad\n", says.constData(), bad);
	fclose(out);
	return bad;
}
