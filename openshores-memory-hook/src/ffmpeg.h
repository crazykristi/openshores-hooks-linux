// The ffmpeg program, needed for videos only. On Windows the launcher can get it, when the user says yes.
#ifndef LAUNCHER_FFMPEG_H
#define LAUNCHER_FFMPEG_H

#include <QtWidgets>
#include <atomic>

QString FfmpegPath();					// Empty: there is none.
bool AskForFfmpeg(QWidget* parent);		// Asks yes or no, and gets it. True: it's there now. Only on Windows.

#ifdef _WIN32
struct FfmpegSource { QString url; qint64 size; QByteArray sha256; };
extern const FfmpegSource kFfmpegSource;
// Downloads the zip, checks it, and puts its ffmpeg.exe in 'folder'. 'got' is the number of bytes so far.
bool FetchFfmpeg(const FfmpegSource& from, const QString& folder, const std::atomic<bool>& stop, std::atomic<qint64>& got, QString* error);
#endif

#endif
