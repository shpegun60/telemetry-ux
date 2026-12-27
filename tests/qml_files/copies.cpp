// A copy that was changed here, and everything that could cost it. Every copy on the disk is changed - of two devices, in
// two folders, and the device's version beside each - and every pair of events is tried in both orders: one after the other
// had come to rest, both in one turn, and one in the middle of the other. After each the bytes on the disk are the changed
// ones, or a question about those very bytes was answered with Replace; no device's bytes lie in another's folder, and
// there is none that is named by an address. In a program, where the device's file opens beside a changed copy, and in one that
// asks first. MIT.
#include "Checks.hpp"
#include <Telemetry/UX/DeviceBytes.hpp>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QSet>
#include <QtCore/QDirIterator>
#include <QtCore/QMap>
#include <QtCore/QTemporaryDir>

namespace ux = telemetry::ux;
using files::Address;
using files::await;
using files::Who;
using Files = ux::TelemetryFiles;
using IdentityState = telemetry::integration::qt::ConnectionSession::IdentityState;

namespace {
enum class Event {
	ReadAgain,
	ReplaceCopy,
	// Every copy once more, by another program: what was asked before is about other bytes.
	ChangeAgain,
	Reconnect,
	// Reconnected, and the files asked for in the very turn the connection is there: the device has not said who it is.
	AtOnce,
	// The cable pulled, and put back.
	Cut,
	AnotherDevice,
	AnotherFolder,
	CloseTab,
	// The program ends in the middle of whatever it does, and is started again.
	Restart
};
constexpr const char* eventNames[] = {"read again", "replace your copy", "change it again", "reconnect", "read at once", "cut", "another device", "another folder", "close the tab", "restart"};
constexpr int eventCount = 10;

enum class How { Nobody, Cancel, Beside, Replace, LateCancel, LateReplace };
constexpr const char* howNames[] = {"nobody asks", "Cancel", "Beside", "Replace", "Cancel, late", "Replace, late"};

enum class When { AtRest, SameTurn, Halfway };
constexpr const char* whenNames[] = {"", " in the same turn", " in the middle of it"};

// How the copy came to be changed: by another program; in a tab, and saved; the same, with more edits not saved;
// and one of which nobody knows what the device had.
enum class Change { Disk, Tab, Edits, Unknown };

QByteArray changedFrom(QByteArray bytes, char to)
{
	bytes[1] = to;
	bytes[bytes.size() - 2] = to;
	return bytes;
}

class Bench {
public:
	Bench(Change change, bool named, bool askFirst, How how)
	    : change_(change), named_(named), askFirst_(askFirst), given_(how), address_(named ? Who::Pump : Who::Nameless)
	{
		CHECK(dir_.isValid());
	}

	// How much was asked, replaced and read beside a copy: a check in which nothing happens proves nothing.
	unsigned questions = 0, replaced = 0, beside = 0;

	void run(Event first, Event second, When when)
	{
		first_ = first;
		second_ = second;
		when_ = when;
		begin();
		start(first);
		if (when == When::AtRest) {
			finish(first);
			whole("after the first");
			ended_ = false;
		} else if (when == When::Halfway) {
			(void)await([this] { return halfway(); }, 20);
		}
		start(second);
		if (when != When::AtRest)
			finish(first);
		finish(second);
		whole("after the second");
		// What is still asked is answered now, whatever has become of the device and the folder it was asked of.
		for (int left = 8; left > 0 && !files().question().isEmpty(); --left)
			reply(files().question(), how_ == How::LateReplace ? Files::Replace : Files::Cancel);
		CHECK(files::idle(files()));
		whole("after the late answer");
		// And read once more, by somebody who wants to keep his bytes.
		how_ = how_ == How::Nobody ? How::Nobody : How::Cancel;
		if (!files::connected(*session_))
			connectAgain();
		for (const auto& path : {files::settings, files::capture})
			(void)files().open(path);
		CHECK(files::idle(files()));
		whole("read once more");
		for (auto each = mine_.cbegin(); each != mine_.cend(); ++each)
			replaced += files::read(each.key()) != each.value();
		session_.reset();
	}

private:
	Files& files() { return *session_->files(); }
	QString folder(int number) const { return root_ + (number == 0 ? QStringLiteral("/one") : QStringLiteral("/two")); }
	QString place(int number, Who who) const
	{
		return folder(number) + QLatin1Char('/') + (named_ ? files::folderOf(who) : QStringLiteral("127.0.0.1_%1").arg(address_.port()));
	}
	Who here() const { return named_ ? Who::Pump : Who::Nameless; }
	Who other() const { return named_ ? Who::Other : Who::OtherNameless; }

	void put(const QString& in, const QString& path, const QByteArray& device, char to)
	{
		const auto file = in + path;
		const auto copy = changedFrom(device, to);
		CHECK(files::write(file, copy));
		if (change_ != Change::Unknown)
			CHECK(ux::DeviceBytes::keepBytes(in, file, path, device, QDateTime::currentDateTime()).isEmpty());
		mine_.insert(file, copy);
		// Somebody wrote into the version beside it too.
		const auto version = changedFrom(device, char(to + 4));
		CHECK(files::write(in + QStringLiteral("/device versions/latest") + path, version));
		versions_.insert(file, {in, path, version});
	}

	void begin()
	{
		root_ = dir_.filePath(QString::number(++runs_));
		mine_.clear();
		versions_.clear();
		allowed_.clear();
		at_ = changes_ = 0;
		turned_ = ended_ = false;
		how_ = given_;
		for (int number = 0; number < 2; ++number)
			for (const auto& path : {files::settings, files::capture}) {
				put(place(number, here()), path, files::bytesOf(here(), path), number == 0 ? '1' : '2');
				if (named_)
					put(place(number, other()), path, files::bytesOf(other(), path), number == 0 ? '3' : '4');
			}
		address_.turn(here());
		start();
		connectAgain();
		if (change_ != Change::Tab && change_ != Change::Edits)
			return;
		// These two are changed in their tabs, from the device's own bytes.
		for (const auto& path : {files::settings, files::capture}) {
			const auto file = place(0, here()) + path;
			CHECK(files::write(file, files::bytesOf(here(), path)));
			ux::DeviceBytes::changed();
			CHECK(files().open(path) && files::idle(files()));
			auto* content = files().opened()->contentFor(file);
			CHECK(content && content->loaded() && !content->modified());
			content->setEditing(true);
			CHECK(content->overwrite(3, QByteArray("5")) && content->save().isEmpty());
			mine_.insert(file, files::read(file));
			if (change_ == Change::Edits)
				CHECK(content->overwrite(4, QByteArray("6")) && content->modified());
		}
	}

	void start()
	{
		session_ = std::make_unique<ux::TelemetrySession>();
		session_->setPort(address_.port());
		files().setFolder(folder(at_));
		files().setAskFirst(askFirst_);
		QObject::connect(session_.get(), &ux::TelemetrySession::stateChanged, &files(), [this] { ended_ = ended_ || !session_->connected(); });
		QObject::connect(&files(), &Files::opening, &files(), [this](const QString&, const QString&, const QString&, bool apart) { beside += apart; });
		if (how_ == How::Nobody)
			return;
		// As it was when it was asked about, which is told a turn later.
		QObject::connect(&files(), &Files::questionChanged, &files(), [this] {
			if (const auto file = files().question().value(QStringLiteral("file")).toString(); !file.isEmpty())
				askedAbout_ = files::read(file);
		});
		QObject::connect(&files(), &Files::asked, &files(), [this](const QVariantMap& question) {
			++questions;
			if (how_ == How::Cancel || how_ == How::Beside || how_ == How::Replace)
				reply(question, how_ == How::Cancel ? Files::Cancel : how_ == How::Beside ? Files::Beside : Files::Replace);
		});
	}

	void reply(const QVariantMap& question, Files::Answer answer)
	{
		if (answer == Files::Replace)
			allowed_[question.value(QStringLiteral("file")).toString()].insert(askedAbout_);
		(void)files().answer(question.value(QStringLiteral("number")).toInt(), answer);
	}

	void connectAgain() { CHECK(files::connects(*session_)); }

	bool halfway()
	{
		auto* transfers = files().transfers();
		for (int row = 0; row < transfers->rowCount(); ++row)
			if (transfers->stateAt(row) == int(ux::DeviceFileTransfers::State::Reading) &&
			    transfers->data(transfers->index(row), ux::DeviceFileTransfers::ReceivedRole).toULongLong() > 0)
				return true;
		return false;
	}

	void start(Event event)
	{
		switch (event) {
			case Event::ReadAgain:
				(void)files().open(files::capture);
				(void)files().open(files::settings);
				break;
			case Event::ReplaceCopy:
				(void)files().replaceCopy(files::settings);
				(void)files().replaceCopy(files::capture);
				break;
			case Event::ChangeAgain:
				for (auto each = mine_.begin(); each != mine_.end(); ++each) {
					(*each)[7] = char('A' + changes_);
					CHECK(files::write(each.key(), *each));
				}
				++changes_;
				break;
			case Event::AtOnce:
				QObject::connect(session_.get(), &ux::TelemetrySession::stateChanged, &files(), [this] {
					if (session_->connected() && session_->connection()->identityState() == IdentityState::Reading) {
						(void)files().open(files::settings);
						(void)files().open(files::capture);
					}
				});
				session_->close();
				break;
			case Event::Reconnect:
				session_->close();
				break;
			case Event::Cut:
				address_.cut();
				break;
			case Event::AnotherDevice:
				turned_ = !turned_;
				address_.turn(turned_ ? other() : here());
				session_->close();
				break;
			case Event::AnotherFolder:
				at_ = 1 - at_;
				files().setFolder(folder(at_));
				break;
			case Event::CloseTab:
				while (files().opened()->count() > 0) {
					files().transfers()->cancelFor(files().opened()->data(files().opened()->index(0), ux::OpenFiles::LocalFileRole).toString());
					files().opened()->close(0);
				}
				break;
			case Event::Restart:
				session_.reset();
				start();
				break;
		}
	}

	void finish(Event event)
	{
		// The connection it ended, unless another event has ended that one already.
		if (event == Event::Reconnect || event == Event::AtOnce || event == Event::Cut || event == Event::AnotherDevice)
			CHECK(await([&] { return ended_ || !session_->connected(); }));
		if (!session_->connected() || !files::connected(*session_))
			connectAgain();
		CHECK(files::idle(files()));
	}

	void lost(const QString& file, const char* at, const char* what)
	{
		std::printf("  %s, %s%s, %s: %s %s, %s\n", eventNames[int(first_)], eventNames[int(second_)], whenNames[int(when_)], howNames[int(given_)],
		            qPrintable(file.mid(root_.size())), at, what);
		CHECK(!"a changed copy is lost");
	}

	void whole(const char* at)
	{
		for (auto each = mine_.cbegin(); each != mine_.cend(); ++each) {
			const auto now = files::read(each.key());
			if (now == each.value())
				continue;
			// What had been replaced is not there to be changed again, and what was changed since nobody answered for.
			if (!allowed_.value(each.key()).contains(each.value()))
				lost(each.key(), at, "gone without an answer");
			// Replaced, it is the bytes of the device whose folder it is in.
			const auto& version = versions_[each.key()];
			const auto owner = each.key().contains(files::folderOf(Who::Other)) ? other() : here();
			if (named_ && now != files::bytesOf(owner, version.path))
				lost(each.key(), at, "another device's bytes, or half of them");
		}
		for (int number = 0; named_ && number < 2; ++number)
			for (const auto& made : QDir(folder(number)).entryList(QDir::AllEntries | QDir::NoDotAndDotDot))
				if (made != files::folderOf(here()) && made != files::folderOf(other()))
					lost(folder(number) + QLatin1Char('/') + made, at, "made before the device had said who it is");
		for (auto each = versions_.cbegin(); each != versions_.cend(); ++each) {
			const auto& [in, path, bytes] = *each;
			const auto owner = each.key().contains(files::folderOf(Who::Other)) ? other() : here();
			bool kept = false;
			for (const auto& version : QDir(in + QStringLiteral("/device versions")).entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
				const auto file = in + QStringLiteral("/device versions/") + version + path;
				if (!QFileInfo::exists(file))
					continue;
				const auto now = files::read(file);
				kept = kept || now == bytes;
				if (named_ && now != bytes && now != files::bytesOf(owner, path))
					lost(file, at, "a version of another device, or half of one");
			}
			if (!kept)
				lost(in + QStringLiteral("/device versions/…") + path, at, "a changed version is gone");
		}
		++checks::count;
	}

	struct Version {
		QString in, path;
		QByteArray bytes;
	};
	const Change change_;
	const bool named_, askFirst_;
	const How given_;
	How how_ = How::Nobody;
	Address address_;
	QTemporaryDir dir_;
	QString root_;
	int runs_ = 0, at_ = 0;
	bool turned_ = false;
	// The connection has gone since the event began.
	bool ended_ = false;
	Event first_{}, second_{};
	When when_{};
	std::unique_ptr<ux::TelemetrySession> session_;
	QMap<QString, QByteArray> mine_;
	QMap<QString, Version> versions_;
	// With the bytes that the question was about.
	QMap<QString, QSet<QByteArray>> allowed_;
	QByteArray askedAbout_;
	int changes_ = 0;
};

void every(Change change, bool named, bool askFirst, const std::vector<How>& hows)
{
	for (const auto how : hows) {
		Bench bench(change, named, askFirst, how);
		QElapsedTimer time;
		time.start();
		for (int first = 0; first < eventCount; ++first)
			for (int second = 0; second < eventCount; ++second)
				for (const auto when : {When::AtRest, When::SameTurn, When::Halfway})
					// All three for every pair take some twenty minutes: otherwise each answer has another one.
					if (qEnvironmentVariableIsSet("TELEMETRY_ALL") || (first + second + int(how)) % 3 == int(when))
						bench.run(Event(first), Event(second), when);
		std::printf("  %-14s %u questions, %u copies replaced, %u read beside, %.1f s\n", howNames[int(how)], bench.questions, bench.replaced,
		            bench.beside, double(time.elapsed()) / 1000);
		CHECK((bench.questions > 0) == (how != How::Nobody));
		CHECK((bench.replaced > 0) == (how == How::Replace || how == How::LateReplace));
		CHECK((bench.beside > 0) == (!askFirst || how == How::Beside));
	}
}

const std::vector<How> all{How::Nobody, How::Cancel, How::Beside, How::Replace, How::LateCancel, How::LateReplace};
// Those that differ in what they risk.
const std::vector<How> some{How::Nobody, How::Replace, How::LateReplace};
} // namespace

const std::vector<std::pair<const char*, void (*)()>>& files::copyScenarios()
{
	static const std::vector<std::pair<const char*, void (*)()>> scenarios{
	    {"copies", [] { every(Change::Disk, true, false, some); }},
	    {"copies-ask-first", [] { every(Change::Disk, true, true, all); }},
	    {"copies-tab", [] { every(Change::Tab, true, false, some); }},
	    {"copies-edits", [] { every(Change::Edits, true, false, some); }},
	    {"copies-edits-ask-first", [] { every(Change::Edits, true, true, some); }},
	    {"copies-unknown", [] { every(Change::Unknown, true, false, some); }},
	    {"copies-nameless", [] { every(Change::Disk, false, false, some); }}};
	return scenarios;
}
