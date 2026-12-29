// Asks for a folder. Not with the desktop's own window: KDE's for Qt 5 doesn't take the folder that is clicked, so that its
// Open button does nothing, or gives the folder that it began in.
#ifndef FOLDERPICKER_H
#define FOLDERPICKER_H

#include "fit.h"

inline QString PickFolder(QWidget* parent, const QString& title, const QString& from)
{
	QFileDialog dialog(parent, title);
	dialog.setOption(QFileDialog::DontUseNativeDialog);
	dialog.setFileMode(QFileDialog::Directory);
	dialog.setOption(QFileDialog::ShowDirsOnly);		// The mode turns it off.
	dialog.setAcceptMode(QFileDialog::AcceptOpen);
	// The folder may not be there yet: then the nearest one that is.
	QString start = from.isEmpty() ? QDir::homePath() : QDir::cleanPath(from);
	while(!QFileInfo(start).isDir() && QFileInfo(start).path() != start)
		start = QFileInfo(start).path();
	dialog.setDirectory(start);
	QList<QUrl> places{ QUrl("file:") };
	for(auto l : { QStandardPaths::HomeLocation, QStandardPaths::DesktopLocation, QStandardPaths::DownloadLocation, QStandardPaths::MusicLocation, QStandardPaths::PicturesLocation, QStandardPaths::MoviesLocation })
	{
		const QUrl place = QUrl::fromLocalFile(QStandardPaths::writableLocation(l));
		if(QFileInfo(place.toLocalFile()).isDir() && !places.contains(place))
			places << place;
	}
	for(const QStorageInfo& disk : QStorageInfo::mountedVolumes())
		if(disk.isReady() && (disk.rootPath().startsWith("/mnt/") || disk.rootPath().startsWith("/media/") || disk.rootPath().startsWith("/run/media/")))
			if(!places.contains(QUrl::fromLocalFile(disk.rootPath())))
				places << QUrl::fromLocalFile(disk.rootPath());
	dialog.setSidebarUrls(places);
	FitToScreen(&dialog, QSize(qMax(dialog.width(), 900), qMax(dialog.height(), 560)));
	if(auto split = dialog.findChild<QSplitter*>())
		split->setSizes({ 200, 700 });
	return dialog.exec() == QDialog::Accepted ? dialog.selectedFiles().value(0) : QString();
}

#endif
