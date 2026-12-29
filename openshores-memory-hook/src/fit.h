// Windows that stay on the screen, whatever its size and the size of the letters.
#ifndef FIT_H
#define FIT_H

#include <QtWidgets>

// Not larger than the screen, with room for the title bar.
inline void FitToScreen(QWidget* window, QSize wanted)
{
	QScreen* screen = window->parentWidget() ? window->parentWidget()->window()->screen() : window->screen();
	const QSize room = (screen ? screen : QGuiApplication::primaryScreen())->availableGeometry().size();
	window->resize(wanted.boundedTo(QSize(room.width() * 95 / 100, room.height() * 90 / 100)));
}

// A path has no spaces, and a label breaks its lines only there.
inline QString Breakable(QString path) { return path.replace("/", "/" + QString(QChar(0x200B))); }

// Text that is shortened in its middle when there is no room for it.
class ShortLabel : public QLabel
{
public:
	explicit ShortLabel(const QString& text = QString()) : QLabel(text) { setTextFormat(Qt::PlainText); setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred); }
	QSize minimumSizeHint() const override { return { fontMetrics().averageCharWidth() * 12, QLabel::minimumSizeHint().height() }; }

protected:
	void paintEvent(QPaintEvent*) override
	{
		QPainter p(this);
		style()->drawItemText(&p, contentsRect(), Qt::AlignLeft | Qt::AlignVCenter, palette(), isEnabled(), fontMetrics().elidedText(text(), Qt::ElideMiddle, contentsRect().width()), foregroundRole());
	}
};

// A warning about several things: a few in sight, all of them behind "Show Details".
inline void Tell(QWidget* parent, const QString& title, const QString& text, const QStringList& things)
{
	const int most = 6;
	QStringList lines;
	for(const QString& t : things.mid(0, most))
		lines << Breakable(t);
	if(things.size() > most)
		lines << QString("… and %1 more.").arg(things.size() - most);
	QMessageBox box(QMessageBox::Warning, title, (text.isEmpty() ? QString() : text + "\n") + lines.join('\n'), QMessageBox::Ok, parent);
	box.setTextFormat(Qt::PlainText);
	if(things.size() > most)
		box.setDetailedText(things.join('\n'));
	box.exec();
}

#endif
