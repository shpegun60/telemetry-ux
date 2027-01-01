// Random orders of many events, by two windows over one folder and a person who writes into every copy, into its versions and
// into a folder of downloads. Every byte somebody wrote has a mark of its own. After each event it is on the disk, or in the tab
// it was typed in, or it was given up: in an answer to a question about exactly it, or by Try again of a row that says it replaces
// it. And a program that is ended by force in the middle of its reads. By the review of these files. MIT.
#include "Checks.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <QtCore/QDir>
#include <QtCore/QDirIterator>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QRandomGenerator>
#include <QtCore/QSet>
#include <QtCore/QTemporaryDir>
#include <array>

namespace ux = telemetry::ux;
using files::Address;
using files::await;
using files::Who;
using Files = ux::TelemetryFiles;
using Transfers = ux::DeviceFileTransfers;

namespace {
QRandomGenerator dice;
int roll(int below) { return int(dice.bounded(below)); }

int marks = 0;
QByteArray mark() { return "#" + QByteArray::number(++marks).rightJustified(7, '0'); }

struct Window {
	std::unique_ptr<ux::TelemetrySession> session;
	bool asks = true;
	Files& files() { return *session->files(); }
};

struct Edit {
	int window;
	QPointer<ux::FileContent> content;
	QByteArray bytes, tag;
};

class World {
public:
	explicit World(quint32 seed) : seed_(seed)
	{
		dice.seed(seed);
		CHECK(dir_.isValid());
	}
	unsigned replaced = 0, moved = 0, steps = 0;

	bool run(int length)
	{
		for (auto& each : address_)
			each.slow(roll(4));
		for (int at = 0; at < 2; ++at)
			start(at);
		for (auto& each : windows_)
			(void)files::connects(*each.session);
		for (int step = 0; step < length && good_; ++step) {
			QElapsedTimer time;
			time.start();
			event();
			if (time.elapsed() > 3000)
				std::printf("  slow %lld ms: %s\n", time.elapsed(), qPrintable(history_.value(history_.size() - 1)));
			++steps;
			whole("");
		}
		for (auto& each : windows_)
			(void)await([&] { return each.files().transfers()->activeCount() == 0; }, 20000);
		whole("at the end");
		for (auto& each : windows_)
			each.session.reset();
		return good_;
	}

private:
	QString root(int which) const { return which == 2 ? QString() : dir_.filePath(which == 0 ? QStringLiteral("one") : QStringLiteral("two")); }
	void note(const QString& what) { history_ << what; }
	static QString shortOf(const QString& file) { return file.section(QLatin1Char('/'), -5); }

	void start(int at)
	{
		auto& window = windows_[at];
		window.session = std::make_unique<ux::TelemetrySession>();
		window.session->setPort(address_[at].port());
		window.files().setFolder(root(0));
		// As it was when it was asked, which is told a turn later.
		QObject::connect(&window.files(), &Files::questionChanged, &window.files(), [this, at] {
			if (const auto question = windows_[at].files().question(); !question.isEmpty())
				snap(at, question);
		});
		QObject::connect(&window.files(), &Files::asked, &window.files(), [this, at](const QVariantMap& question) {
			auto& mine = windows_[at];
			// Replace more often than the others: it is the answer that may lose something.
			const int how = std::array{0, 1, 1, 1, 1, 2, 3, 3}.at(std::size_t(roll(8)));
			if (how < 3) {
				note(QStringLiteral("  [%1] at once %2").arg(at).arg(how));
				reply(mine, question, Files::Answer(how));
			}
		});
	}

	struct Asked {
		QList<QByteArray> disk;
		QByteArray edits;
	};
	void snap(int at, const QVariantMap& question)
	{
		Asked now;
		if (question.value(QStringLiteral("what")) == QStringLiteral("copy")) {
			const auto file = question.value(QStringLiteral("file")).toString();
			now.disk << files::read(file);
			if (auto* content = windows_[at].files().opened()->contentFor(file); content && content->modified()) {
				now.edits = content->bytes();
				if (!question.value(QStringLiteral("edited")).toBool())
					fail(QStringLiteral("edits not said in the question of ") + file);
			}
		} else {
			for (const auto& each : question.value(QStringLiteral("files")).toList())
				now.disk << files::read(each.toMap().value(QStringLiteral("file")).toString());
		}
		snaps_.insert(QStringLiteral("%1:%2").arg(at).arg(question.value(QStringLiteral("number")).toInt()), now);
	}
	void reply(Window& window, const QVariantMap& question, Files::Answer how)
	{
		const int at = int(&window - windows_);
		const auto snap = snaps_.value(QStringLiteral("%1:%2").arg(at).arg(question.value(QStringLiteral("number")).toInt()));
		if (how == Files::Replace) {
			for (const auto& each : snap.disk)
				allowed_.insert(each);
			allowedEdits_.insert(snap.edits);
		}
		(void)window.files().answer(question.value(QStringLiteral("number")).toInt(), how);
	}

	QStringList copies(const QString& filter = {}) const
	{
		QStringList all;
		for (QDirIterator each(dir_.path(), QDir::Files, QDirIterator::Subdirectories); each.hasNext();) {
			const auto file = each.next();
			// Not into the half of one that is being read.
			if (!file.contains(QStringLiteral(".device-bytes")) && (file.endsWith(QStringLiteral(".csv")) || file.endsWith(QStringLiteral(".bin"))) && (filter.isEmpty() || file.contains(filter)))
				all << file;
		}
		all.sort();
		return all;
	}

	QString anyPath() const { return QStringList{files::settings, files::events, files::capture}.at(roll(3)); }

	void event()
	{
		const int at = roll(2);
		auto& window = windows_[at];
		auto& f = window.files();
		auto* transfers = f.transfers();
		const auto who = QStringLiteral("[%1] ").arg(at);
		switch (roll(27)) {
			case 0: case 1: {
				const auto path = anyPath();
				note(who + QStringLiteral("open ") + path);
				(void)f.open(path);
				break;
			}
			case 2: {
				const auto path = anyPath();
				note(who + QStringLiteral("beside ") + path);
				(void)f.openBeside(path);
				break;
			}
			case 3: case 24: case 25: case 26: {
				const auto path = anyPath();
				note(who + QStringLiteral("replace ") + path);
				(void)f.replaceCopy(path);
				break;
			}
			case 4: case 5: case 6: {
				// Somebody writes into a copy, or a version, with another program.
				const auto all = copies();
				if (all.isEmpty())
					break;
				const auto file = all.at(roll(int(all.size())));
				auto bytes = files::read(file);
				if (bytes.size() < 8)
					break;
				const auto tag = mark();
				const auto old = bytes;
				bytes.replace(roll(int(bytes.size()) - 7), 8, tag);
				if (roll(4) == 0)
					bytes += "+";
				note(QStringLiteral("write %1 into %2").arg(QString::fromLatin1(tag), shortOf(file)));
				(void)files::write(file, bytes);
				forgetAt(file, old);
				live_ << Live{bytes, tag, file};
				break;
			}
			case 7: case 8: {
				auto* content = tab(window);
				if (!content || !content->loaded() || content->loading() || !content->readOnlyReason().isEmpty() || content->bytes().size() < 9)
					break;
				content->setEditing(true);
				const auto tag = mark();
				if (!content->overwrite(roll(int(content->bytes().size()) - 8), tag))
					break;
				note(who + QStringLiteral("type %1 into %2").arg(QString::fromLatin1(tag), shortOf(content->localFile())));
				edits_.removeIf([&](const Edit& each) { return each.content == content; });
				edits_ << Edit{at, content, content->bytes(), tag};
				break;
			}
			case 9: case 10: {
				auto* content = tab(window);
				if (!content || !content->modified())
					break;
				save(who, content);
				break;
			}
			case 11: {
				auto* content = tab(window);
				if (!content)
					break;
				close(who, window, content);
				break;
			}
			case 12: {
				note(who + QStringLiteral("cancel all"));
				transfers->cancelAll();
				break;
			}
			case 13: {
				if (transfers->rowCount() == 0)
					break;
				const int row = roll(transfers->rowCount());
				note(who + QStringLiteral("try again row %1 %2 (state %3)").arg(row).arg(shortOf(transfers->localFileAt(row))).arg(transfers->stateAt(row)));
				// It says that it replaces what it found there.
				if (transfers->data(transfers->index(row), Transfers::ResultRole).toString().endsWith(QStringLiteral("Try again replaces it.")))
					allowed_.insert(files::read(transfers->localFileAt(row)));
				(void)transfers->retry(row);
				break;
			}
			case 14: {
				note(who + QStringLiteral("clear finished"));
				transfers->clearFinished();
				break;
			}
			case 15: {
				const int which = roll(5);
				note(who + QStringLiteral("folder %1").arg(which > 2 ? 0 : which));
				f.setFolder(root(which > 2 ? 0 : which));
				break;
			}
			case 16: {
				const int how = roll(4);
				note(who + QStringLiteral("connection %1").arg(how));
				if (how == 0)
					address_[at].cut();
				else if (how == 1)
					window.session->close();
				else if (how == 2) {
					address_[at].turn(roll(3) == 0 ? Who::Other : Who::Pump);
					window.session->close();
				}
				QTest::qWait(roll(20));
				if (how < 3)
					(void)files::connects(*window.session);
				break;
			}
			case 17: {
				const auto name = QStringList{QStringLiteral("Pump"), QStringLiteral("Zeta"), QStringLiteral("Alpha")}.at(roll(3));
				note(who + QStringLiteral("rename ") + name);
				(void)window.session->connection()->rename(name);
				break;
			}
			case 18: case 19: {
				if (f.question().isEmpty())
					break;
				const int how = roll(4);
				note(who + QStringLiteral("late answer %1 to %2").arg(how).arg(f.question().value(QStringLiteral("number")).toInt()));
				reply(window, f.question(), Files::Answer(how));
				break;
			}
			case 20: {
				note(QStringLiteral("the device's own changes"));
				const auto path = anyPath();
				const char to = char('A' + roll(26));
				for (auto& each : address_)
					each.change(Who::Pump, path, to);
				break;
			}
			case 21: {
				// The program ends, with whatever it does, and is started again. Its tabs are given up.
				note(who + QStringLiteral("restart"));
				edits_.removeIf([&](const Edit& each) { return each.window == at; });
				window.session.reset();
				start(at);
				(void)files::connects(*window.session);
				break;
			}
			case 22: {
				if (roll(3) == 0) {
					// The drive goes, and comes back.
					const auto here = root(0), away = dir_.filePath(QStringLiteral("away"));
					const bool gone = QDir().rename(here, away);
					note(QStringLiteral("the folder goes %1").arg(gone));
					QTest::qWait(roll(60));
					if (gone) {
						// What came there meanwhile stays too.
						if (QFileInfo::exists(here))
							(void)QDir().rename(here, dir_.filePath(QStringLiteral("meanwhile%1").arg(++meanwhile_)));
						const bool back = QDir().rename(away, here);
						note(QStringLiteral("the folder is back %1").arg(back));
						ux::DeviceBytes::changed();
					}
					break;
				}
				note(who + QStringLiteral("download into bench"));
				(void)f.downloadInto({files::settings, files::capture, files::events}, dir_.filePath(QStringLiteral("bench")));
				break;
			}
			default: {
				const int how = roll(3);
				note(QStringLiteral("time %1").arg(how));
				if (how == 0)
					QCoreApplication::processEvents();
				else if (how == 1)
					QTest::qWait(roll(12));
				else
					for (auto& each : windows_)
						(void)await([&] { return each.files().transfers()->activeCount() == 0; }, 20000);
				break;
			}
		}
	}
	ux::FileContent* tab(Window& window)
	{
		auto* opened = window.files().opened();
		if (opened->count() == 0)
			return nullptr;
		return qobject_cast<ux::FileContent*>(opened->data(opened->index(roll(opened->count())), ux::OpenFiles::ContentRole).value<QObject*>());
	}
	void save(const QString& who, ux::FileContent* content)
	{
		const auto file = content->localFile();
		const auto old = files::read(file);
		const auto why = content->save();
		note(who + QStringLiteral("save %1: \"%2\"").arg(shortOf(file), why));
		if (!why.isEmpty())
			return;
		// What another program had written there he writes over himself.
		forgetAt(file, old);
		for (auto each = edits_.begin(); each != edits_.end();)
			if (each->content == content) {
				live_ << Live{each->bytes, each->tag, file};
				each = edits_.erase(each);
			} else {
				++each;
			}
	}
	void close(const QString& who, Window& window, ux::FileContent* content)
	{
		if (content->modified()) {
			if (roll(2) == 0)
				save(who, content);
			else
				edits_.removeIf([&](const Edit& each) { return each.content == content; });
		}
		note(who + QStringLiteral("close ") + shortOf(content->localFile()));
		edits_.removeIf([&](const Edit& each) { return each.content == content; });
		window.files().transfers()->cancelFor(content->localFile());
		if (const int row = window.files().opened()->rowOf(content->localFile()); row >= 0)
			window.files().opened()->close(row);
	}

	struct Live {
		QByteArray bytes, tag;
		QString file;
	};
	// The one who writes over bytes gives them up, unless they are somewhere else too.
	void forgetAt(const QString& file, const QByteArray& old)
	{
		Q_UNUSED(file);
		live_.removeIf([&](const Live& each) { return each.bytes == old; });
	}

	void fail(const QString& what)
	{
		if (!good_)
			return;
		good_ = false;
		std::printf("LOST seed %u: %s\n", seed_, qPrintable(what));
		for (const auto& each : history_)
			std::printf("    %s\n", qPrintable(each));
		for (const auto& each : files::listed(dir_.path()))
			std::printf("      %s\n", qPrintable(each.mid(dir_.path().size())));
	}

	void whole(const char* at)
	{
		if (!good_)
			return;
		if (!live_.isEmpty()) {
			QSet<QByteArray> there;
			for (const auto& file : copies())
				there.insert(files::read(file));
			for (auto each = live_.begin(); each != live_.end();) {
				if (files::read(each->file) == each->bytes) {
					++each;
				} else if (there.contains(each->bytes)) {
					++moved;
					// A copy itself is moved by nobody but by a new name of its device.
					each->file.clear();
					for (const auto& file : copies())
						if (files::read(file) == each->bytes)
							each->file = file;
					++each;
				} else if (allowed_.contains(each->bytes)) {
					++replaced;
					each = live_.erase(each);
				} else {
					return fail(QStringLiteral("%1 that was in %2 %3").arg(QString::fromLatin1(each->tag), shortOf(each->file), QLatin1String(at)));
				}
			}
		}
		for (auto each = edits_.begin(); each != edits_.end();) {
			if (each->content && each->content->bytes() == each->bytes) {
				++each;
			} else if (allowedEdits_.contains(each->bytes)) {
				++replaced;
				each = edits_.erase(each);
			} else {
				return fail(QStringLiteral("edits %1 of a tab [%2] %3").arg(QString::fromLatin1(each->tag)).arg(each->window).arg(QLatin1String(at)));
			}
		}
		++checks::count;
	}

	const quint32 seed_;
	// The device takes one host at a time: each window has the same pump at an address of its own.
	Address address_[2];
	QTemporaryDir dir_;
	Window windows_[2];
	QList<Live> live_;
	QList<Edit> edits_;
	QHash<QString, Asked> snaps_;
	QSet<QByteArray> allowed_, allowedEdits_;
	QStringList history_;
	int meanwhile_ = 0;
	bool good_ = true;
};
} // namespace

namespace {
int of(const char* name, int otherwise) { return qEnvironmentVariableIsSet(name) ? qEnvironmentVariableIntValue(name) : otherwise; }

void orders()
{
	// TELEMETRY_SEEDS=2000 for a night, TELEMETRY_SEED=77 with TELEMETRY_SEEDS=1 for one again.
	const int from = of("TELEMETRY_SEED", 1), count = of("TELEMETRY_SEEDS", 60), length = of("TELEMETRY_STEPS", 60);
	unsigned replaced = 0, moved = 0, steps = 0, lost = 0;
	QElapsedTimer time;
	time.start();
	for (int seed = from; seed < from + count; ++seed) {
		World world{quint32(seed)};
		lost += !world.run(length);
		replaced += world.replaced;
		moved += world.moved;
		steps += world.steps;
	}
	std::printf("  %d seeds from %d, %u steps, %u replaced by an answer, %u moved, %u lost, %.1f s\n", count, from, steps, replaced, moved, lost, double(time.elapsed()) / 1000);
	CHECK(lost == 0 && (count < 20 || (replaced > 0 && moved > 0)));
}
} // namespace

// The child: reads and reads, until it is ended by force.
int files::reads(const QStringList& arguments)
{
	ux::TelemetrySession session;
	session.setPort(arguments.value(2).toInt());
	auto& files = *session.files();
	files.setFolder(arguments.value(3));
	QObject::connect(&files, &Files::finished, &files, [&](const QString& path) { QTimer::singleShot(0, &files, [&files, path] { (void)files.open(path); }); }, Qt::QueuedConnection);
	if (!files::connects(session))
		return 3;
	std::printf("up\n");
	std::fflush(stdout);
	for (const auto& path : {files::settings, files::events, files::capture})
		(void)files.open(path);
	return QCoreApplication::exec();
}

namespace {
void killed()
{
	Address address;
	QTemporaryDir dir;
	const auto root = dir.filePath(QStringLiteral("devices"));
	const auto device = root + QLatin1Char('/') + files::folderOf(Who::Pump);
	dice.seed(7);
	int kills = 0, versions = 0, left = 0, bad = 0, noLatest = 0;
	// What the person wrote: the settings' copy once, into the version beside it again and again.
	QList<QByteArray> mine;
	CHECK(files::write(device + files::settings, "the settings of a person"));
	mine << "the settings of a person";
	const auto latest = device + QStringLiteral("/device versions/latest") + files::settings;
	for (; kills < of("TELEMETRY_KILLS", 40); ++kills) {
		// Not over one of his own that no child has come to yet: then it is this that has lost it.
		if (kills % 2 == 0 && !mine.contains(files::read(latest))) {
			const auto tag = "a version of a person " + QByteArray::number(kills);
			CHECK(files::write(latest, tag));
			mine << tag;
		}
		QProcess program;
		program.start(QCoreApplication::applicationFilePath(), {QStringLiteral("child"), QString::number(address.port()), root});
		CHECK(program.waitForStarted());
		CHECK(await([&] { return program.canReadLine() || program.state() == QProcess::NotRunning; }));
		QTest::qWait(roll(120));
		address.change(Who::Pump, files::settings, char('A' + kills % 26));
		QTest::qWait(roll(40));
		program.kill();
		CHECK(program.waitForFinished());
		QSet<QByteArray> there;
		versions = left = 0;
		for (QDirIterator each(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); each.hasNext();) {
			const auto file = each.next();
			if (file.contains(QStringLiteral(".device-bytes")))
				continue;
			const auto bytes = files::read(file);
			there.insert(bytes);
			versions += file.contains(QStringLiteral("device versions")) && file.endsWith(QStringLiteral("settings.csv"));
			left += !file.endsWith(QStringLiteral(".csv")) && !file.endsWith(QStringLiteral(".bin"));
		}
		noLatest += !QFileInfo::exists(latest);
		for (const auto& each : mine)
			if (!there.contains(each)) {
				++bad;
				std::printf("LOST after kill %d: %s\n", kills, each.constData());
			}
		if (bad)
			break;
	}
	std::printf("  %d kills, %d versions kept, %d halves of a file left, %d times without a latest, %d lost\n", kills, versions, left, noLatest, bad);
	CHECK(bad == 0);
}
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::orderScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> all{{"orders", orders}, {"killed", killed}};
	return all;
}
