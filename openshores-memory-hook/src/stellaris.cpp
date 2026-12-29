#include "stellaris.h"

namespace {

// The game's own form: name = value, name = { ... }, and # until the end of the line.
struct Node { QString key, value; QVector<Node> inside; };

QStringList Tokens(const QByteArray& file)
{
	QStringList tokens;
	QString text = QString::fromUtf8(file);
	if(text.startsWith(QChar(0xfeff)))
		text.remove(0, 1);
	for(int i = 0; i < text.size();)
	{
		const QChar c = text[i];
		if(c == '#')
			while(i < text.size() && text[i] != '\n')
				i++;
		else if(c == '"')
		{
			const int end = text.indexOf('"', i + 1);
			tokens << "\"" + text.mid(i + 1, (end < 0 ? text.size() : end) - i - 1);
			i = end < 0 ? text.size() : end + 1;
		}
		else if(c == '{' || c == '}' || c == '=')
		{
			tokens << c;
			i++;
		}
		else if(c.isSpace())
			i++;
		else
		{
			const int from = i;
			while(i < text.size() && !text[i].isSpace() && !QString("{}=#\"").contains(text[i]))
				i++;
			tokens << text.mid(from, i - from);
		}
	}
	return tokens;
}

QString Plain(const QString& token) { return token.startsWith('"') ? token.mid(1) : token; }

QVector<Node> Parse(const QStringList& tokens, int& at, int depth)
{
	QVector<Node> nodes;
	while(at < tokens.size())
	{
		if(tokens[at] == "}")
		{
			at++;
			if(depth)
				break;
			continue;
		}
		Node n;
		if(tokens[at] != "{" && tokens[at] != "=")
			n.key = Plain(tokens[at++]);
		if(at < tokens.size() && tokens[at] == "=")
			at++;
		else if(!n.key.isEmpty())
		{
			nodes << n;		// A word by itself.
			continue;
		}
		if(at < tokens.size() && tokens[at] == "{")
		{
			at++;
			if(depth > 20)
				return nodes;
			n.inside = Parse(tokens, at, depth + 1);
		}
		else if(at < tokens.size() && tokens[at] != "}")
			n.value = Plain(tokens[at++]);
		nodes << n;
	}
	return nodes;
}

QString Value(const Node& n, const char* key)
{
	for(const Node& i : n.inside)
		if(i.key == key)
			return i.value;
	return {};
}

// "advisor_notification_fleet_destroyed_01" is for "fleet_destroyed".
QString EventOf(QString name)
{
	static const QRegularExpression number("[_ ]*\\d+$");
	name = name.toLower().remove(number);
	if(name.startsWith("advisor_sample") || name.startsWith("advisor_generic_phrase"))
		return "sample";
	return name.startsWith("advisor_notification_") ? name.mid(21) : QString();
}

QString DescribedName(const QString& mod)
{
	QFile f(mod + "/descriptor.mod");
	if(!f.open(QIODevice::ReadOnly))
		return {};
	const QStringList tokens = Tokens(f.read(1 << 20));
	int at = 0;
	for(const Node& n : Parse(tokens, at, 0))
		if(n.key == "name")
			return n.value;
	return {};
}

void AddFile(QStringList& files, const QString& path)
{
	if(!files.contains(path))
		files << path;
}

void Read(const QString& mod, QVector<StellarisVoice>& voices)
{
	const QString sound = QDir(mod + "/sound").canonicalPath();
	// The files as they are there: a mod for Windows doesn't care about capitals.
	QHash<QString, QString> there;
	QDirIterator files(sound, { "*.wav", "*.ogg", "*.mp3", "*.flac" }, QDir::Files, QDirIterator::Subdirectories);
	for(int i = 0; files.hasNext() && i < 20000; i++)
	{
		const QString path = files.next();
		there[path.mid(sound.size() + 1).toLower()] = path;		// Only what is in the mod's own folder can be found.
	}
	const auto find = [&](QString file) {
		file = QDir::cleanPath(file.replace('\\', '/').toLower());
		if(file.startsWith("sound/"))
			file.remove(0, 6);
		return there.value(file); };

	QHash<QString, QString> sounds;			// Its name: its file.
	QHash<QString, QStringList> effects;	// Its name: its sounds.
	QVector<Node> groups;
	for(const QFileInfo& f : QDir(sound).entryInfoList({ "*.asset" }, QDir::Files, QDir::Name))
	{
		QFile file(f.filePath());
		if(file.size() > (8 << 20) || !file.open(QIODevice::ReadOnly))
			continue;
		const QStringList tokens = Tokens(file.readAll());
		int at = 0;
		for(const Node& n : Parse(tokens, at, 0))
		{
			if(n.key == "sound")
				sounds[Value(n, "name").toLower()] = find(Value(n, "file"));
			else if(n.key == "soundgroup")
				groups << n;
			else if(n.key == "soundeffect")
			{
				QStringList& of = effects[Value(n, "name").toLower()];
				for(const Node& s : n.inside)
					if(s.key == "sounds")
						for(const Node& one : s.inside)
							of << (one.key == "weighted_sound" ? Value(one, "sound") : one.value).toLower();
			}
		}
	}
	QString name = DescribedName(mod);
	if(name.isEmpty())
		name = QFileInfo(mod).fileName();
	QVector<StellarisVoice> found;
	for(const Node& g : groups)
	{
		StellarisVoice v;
		v.folder = mod;
		v.name = groups.size() > 1 ? name + " - " + Value(g, "name") : name;
		QHash<QString, QString> own = sounds;
		for(const Node& n : g.inside)
			if(n.key == "soundoverride")
			{
				const QString path = find(Value(n, "file")), event = EventOf(Value(n, "name"));
				own[Value(n, "name").toLower()] = path;
				if(!path.isEmpty() && !event.isEmpty())
					AddFile(v.events[event], path);
			}
		for(const Node& n : g.inside)
			if(n.key == "soundeffectoverrides")
				for(const Node& o : n.inside)
				{
					const QString event = EventOf(o.key);
					for(const QString& s : effects.value(o.value.toLower()))
						if(!event.isEmpty() && !own.value(s).isEmpty())
							AddFile(v.events[event], own.value(s));
				}
		found << v;
	}
	if(found.isEmpty())
	{
		StellarisVoice v;
		v.folder = mod;
		v.name = name;
		found << v;
	}
	// Files with an event's name that the list leaves out.
	if(found.size() == 1)
	{
		QMap<QString, QStringList> more;
		for(const QString& key : QStringList(there.keys()))
		{
			const QString event = EventOf(QFileInfo(there[key]).completeBaseName());
			if(!event.isEmpty() && !found[0].events.contains(event))
				more[event] << there[key];
		}
		for(auto m = more.begin(); m != more.end(); ++m)
		{
			m->sort();
			found[0].events[m.key()] = *m;
		}
	}
	for(StellarisVoice& v : found)
	{
		for(auto e = v.events.begin(); e != v.events.end();)
			e = e->isEmpty() ? v.events.erase(e) : std::next(e);
		if(!v.events.isEmpty())
			voices << v;
	}
}

// Sound files without a list: "base_defenses_offline.wav" is for "base_defenses_offline".
void ReadLoose(const QString& folder, const QFileInfoList& files, QVector<StellarisVoice>& voices)
{
	static const QRegularExpression end("[_ -]*\\d*[_ -]*$");
	StellarisVoice v;
	v.folder = folder;
	v.name = QFileInfo(folder).fileName();
	for(const QFileInfo& f : files)
	{
		const QString name = f.completeBaseName();
		QString event = EventOf(name);
		if(event.isEmpty())
			event = name.toLower().replace(' ', '_').remove(end);
		if(!event.isEmpty())
			AddFile(v.events[event], f.filePath());
	}
	voices << v;
}

void Search(const QString& folder, int depth, int& left, QVector<StellarisVoice>& voices)
{
	if(--left < 0)
		return;
	if(QFileInfo(folder + "/sound").isDir())
	{
		Read(folder, voices);
		return;
	}
	const QFileInfoList files = QDir(folder).entryInfoList({ "*.wav", "*.ogg", "*.mp3", "*.flac" }, QDir::Files | QDir::NoSymLinks, QDir::Name);
	if(!files.isEmpty() && files.size() < 5000)
		ReadLoose(folder, files, voices);
	if(depth)
		for(const QFileInfo& f : QDir(folder).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Name | QDir::IgnoreCase))
			Search(f.filePath(), depth - 1, left, voices);
}

} // namespace

QVector<StellarisVoice> FindStellarisVoices(const QString& folder)
{
	QVector<StellarisVoice> voices;
	int left = 5000;
	// Somebody may point at the sound folder itself.
	const QFileInfo f(QDir::cleanPath(folder));
	if(f.fileName().toLower() == "sound" && !QDir(folder).entryList({ "*.asset" }, QDir::Files).isEmpty())
		Read(f.path(), voices);
	else
		Search(folder, 3, left, voices);
	return voices;
}

PackFiles SuggestFrom(const StellarisVoice& voice, const QVector<PackLine>& lines, QSet<QString>* loose)
{
	PackFiles files;
	for(const PackLine& line : lines)
		for(const QString& wanted : line.stellaris)
		{
			const bool fits = !wanted.startsWith('~');
			const QStringList found = voice.events.value(fits ? wanted : wanted.mid(1));
			if(found.isEmpty())
				continue;
			// A speech of 15 seconds is no announcement, if there is something shorter.
			QStringList brief;
			for(const QString& f : found)
			{
				QByteArray sound;
				QString error;
				int rate = 0;
				if(Decode(f, &sound, &rate, &error) && sound.size() / 2 <= 10 * rate)
					brief << f;
			}
			files[line.id] = brief.isEmpty() ? found : brief;
			if(!fits && loose)
				loose->insert(line.id);
			break;
		}
	return files;
}

QString StellarisMods()
{
	const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
	for(const QString& steam : { data + "/Steam", QDir::homePath() + "/.steam/steam", QDir::homePath() + "/.var/app/com.valvesoftware.Steam/.local/share/Steam" })
		if(QFileInfo(steam + "/steamapps/workshop/content/281990").isDir())
			return steam + "/steamapps/workshop/content/281990";
	return {};
}
