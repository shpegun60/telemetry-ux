// The life of every element, one contract for all of them (doc/QmlElements.md):
// what hears an element's signal may do anything - destroy it or another one, move
// it to another path, take its session away, close the session, destroy the
// session - and nothing here is used after it went, and nothing goes on saying it
// is there. The same for what hears the session itself.
//
// Every notify signal of every element, at its first and its second coming, gets
// a handler that does it, while all of them go through a connection's life again
// and again until each handler has acted: one that never did fails by its name.
// The sanitizers of CI see a use after free; the rest is held here. MIT.
#include <Telemetry/Recording/TelemetryHistory.hpp>
#include <Telemetry/TelemetryArray.hpp>
#include <Telemetry/TelemetryCall.hpp>
#include <Telemetry/TelemetryField.hpp>
#include <Telemetry/TelemetryLink.hpp>
#include <Telemetry/TelemetryTraces.hpp>
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <telemetry/Telemetry.hpp>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QFileInfo>
#include <QtCore/QMetaMethod>
#include <QtCore/QTemporaryDir>
#include <QtGui/QGuiApplication>
#include <QtTest/QTest>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <vector>

namespace ux = telemetry::ux;
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;

namespace {
unsigned checks = 0, warnings = 0, acted = 0;

void check(bool ok, int line, const QString& what)
{
	++checks;
	if (!ok) {
		std::fprintf(stderr, "Qml life check %u failed at line %d: %s\n", checks, line,
		             qPrintable(what));
		std::exit(1);
	}
}

#define CHECK(...) check(bool(__VA_ARGS__), __LINE__, QStringLiteral(#__VA_ARGS__))

void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
	if (type != QtDebugMsg && type != QtInfoMsg)
		++warnings;
	std::fprintf(stderr, "Qt: %s\n", qPrintable(text));
}

bool await(const std::function<bool()>& done, int milliseconds = 15000)
{
	QElapsedTimer deadline;
	deadline.start();
	while (!done() && deadline.elapsed() < milliseconds)
		QTest::qWait(5);
	return done();
}

struct Sum {
	float a = 0, b = 0;
};

struct Total {
	float sum = 0;
};

// Past its declared range at times, by the device itself.
float level = 1;
std::array<float, 64> samples{};

Total add(const Sum& request) noexcept
{
	return {request.a + request.b};
}

telemetry::CommandResult reset() noexcept
{
	return telemetry::CommandResult::Executed;
}

constexpr telemetry::Model model{
    telemetry::group("m", telemetry::field("Level", level).unit("V").range(0, 1000),
                     telemetry::field("Samples", samples).unit("A").range(-10, 10),
                     telemetry::command<&reset>("Reset").ask("The level goes back to zero."), telemetry::service<&add>("Add").ask())};

struct Device {
	resource::telemetry::v3::IdentityFile identity;
	tcp::DeviceServer<model, {.rxBytes = 4096, .txBytes = 8192, .files = 1, .pushFields = 4}>
	    server{resource::file(telemetry::protocol::identity::path, identity)};
	qt::DeviceListener listener{server};

	Device()
	{
		CHECK(identity.set("LIFE-0001", "Bench", "Test device", "1.0"));
		CHECK(server.fault() == tcp::DeviceServerFault::None && listener.listen());
	}
};

// Hears one signal of one element, and at its time acts: later when there is
// nothing to act on then, a session that is gone already.
class Actor final : public QObject {
	Q_OBJECT
public:
	Actor(int coming, std::function<bool()> act) : left_(coming), act_(std::move(act))
	{}

	[[nodiscard]] bool acted() const
	{
		return left_ == 0;
	}

public Q_SLOTS:

	void hear()
	{
		if (left_ == 0 || --left_ > 0)
			return;
		if (act_())
			++::acted;
		else
			left_ = 1;
	}

private:
	int left_;
	std::function<bool()> act_;
};

// What a kind of element is about, its name for it, and what is done with one:
// each step by itself, for a step may be its last.
struct Kind {
	const char* name;
	std::function<std::unique_ptr<ux::SessionElement>()> make;
	const char* about;
	const char *good, *other;
	std::vector<std::function<void(ux::SessionElement&, int round)>> steps;
};

struct Element {
	const Kind* kind = nullptr;
	std::unique_ptr<ux::SessionElement> object;
	// None for one that is there to be destroyed by its neighbour.
	std::unique_ptr<Actor> actor;
	QString name;
	bool away = false;

	void on(bool other)
	{
		if (!object)
			return;
		away = other;
		const auto path = QLatin1String(other ? kind->other : kind->good);
		if (qstrcmp(kind->about, "paths") == 0)
			object->setProperty(kind->about, QStringList{path});
		else
			object->setProperty(kind->about, QString(path));
	}
};

enum class Act {
	Destroy,
	DestroyNext,
	Move,
	TakeSession,
	CloseSession,
	DestroySession
};

std::vector<Kind> kindsIn(const QString& folder)
{
	static int files = 0;
	const auto file = [folder] {
		return QDir(folder).filePath(QStringLiteral("%1.sqlite").arg(++files));
	};
	return {
	    {"TelemetryField",
	     [] {
		     return std::make_unique<ux::TelemetryField>();
	     },
	     "path",
	     "m/Level",
	     "m/Nothing",
	     {[](ux::SessionElement& each, int round) {
		      static_cast<ux::TelemetryField&>(each).setInterval(20 + round % 2);
	      },
	      [](ux::SessionElement& each, int round) {
		      (void)static_cast<ux::TelemetryField&>(each).write(1 + round % 50);
	      },
	      [](ux::SessionElement& each, int) {
		      (void)static_cast<ux::TelemetryField&>(each).write(QStringLiteral("no number"));
	      }}},
	    {"TelemetryArray",
	     [] {
		     return std::make_unique<ux::TelemetryArray>();
	     },
	     "path",
	     "m/Samples",
	     "m/Level",
	     {[](ux::SessionElement& each, int round) {
		      static_cast<ux::TelemetryArray&>(each).setInterval(20 + round % 2);
	      },
	      [](ux::SessionElement& each, int round) {
		      static_cast<ux::TelemetryArray&>(each).setActive(round % 4 != 3);
	      }}},
	    {"TelemetryCommand",
	     [] {
		     return std::make_unique<ux::TelemetryCommand>();
	     },
	     "path",
	     "m/Reset",
	     "m/Add",
	     {[](ux::SessionElement& each, int) {
		     (void)static_cast<ux::TelemetryCommand&>(each).execute();
	     }}},
	    {"TelemetryService",
	     [] {
		     return std::make_unique<ux::TelemetryService>();
	     },
	     "path",
	     "m/Add",
	     "m/Reset",
	     {[](ux::SessionElement& each, int round) {
		     (void)static_cast<ux::TelemetryService&>(each).call(
		         QVariantMap{{QStringLiteral("a"), round}, {QStringLiteral("b"), 1}});
	     }}},
	    {"TelemetryTraces",
	     [] {
		     return std::make_unique<ux::TelemetryTraces>();
	     },
	     "paths",
	     "m/Level",
	     "m/Nothing",
	     {[](ux::SessionElement& each, int round) {
		     static_cast<ux::TelemetryTraces&>(each).setInterval(20 + round % 2);
	     }}},
	    {"TelemetryRecorder",
	     [file] {
		     auto recorder = std::make_unique<ux::TelemetryRecorder>();
		     recorder->setFile(file());
		     recorder->setActive(true);
		     return recorder;
	     },
	     "paths",
	     "m/Level",
	     "m/Nothing",
	     {[](ux::SessionElement& each, int round) {
		      static_cast<ux::TelemetryRecorder&>(each).setInterval(20 + round % 2);
	      },
	      [file](ux::SessionElement& each, int round) {
		      if (round % 4 == 1)
			      static_cast<ux::TelemetryRecorder&>(each).setFile(file());
	      },
	      [](ux::SessionElement& each, int round) {
		      static_cast<ux::TelemetryRecorder&>(each).setActive(round % 4 != 3);
	      }}},
	};
}

void life(Act act, const char* what, const QString& folder)
{
	QElapsedTimer taken;
	taken.start();
	Device device;
	std::unique_ptr<ux::TelemetrySession> session;
	const auto kinds = kindsIn(folder);
	std::vector<std::unique_ptr<Element>> all;
	unsigned handlers = 0;
	for (const auto& kind : kinds) {
		const auto sample = kind.make();
		const auto* meta = sample->metaObject();
		for (int at = QObject::staticMetaObject.methodCount(); at < meta->methodCount(); ++at)
			for (int coming = 1;
			     meta->method(at).methodType() == QMetaMethod::Signal && coming <= 2; ++coming) {
				const auto signal = meta->method(at).methodSignature();
				CHECK(meta->method(at).parameterCount() == 0);
				auto element = std::make_unique<Element>();
				element->kind = &kind;
				element->object = kind.make();
				element->name = QStringLiteral("%1.%2 at its coming %3, %4")
				                    .arg(QLatin1String(kind.name), QLatin1String(signal))
				                    .arg(coming)
				                    .arg(QLatin1String(what));
				auto* self = element.get();
				Element* next = nullptr;
				if (act == Act::DestroyNext) {
					all.push_back(std::make_unique<Element>());
					next = all.back().get();
					next->kind = &kind;
					next->object = kind.make();
				}
				element->actor = std::make_unique<Actor>(coming, [self, act, next, &session] {
					switch (act) {
						case Act::Destroy:
							self->object.reset();
							return true;
						case Act::DestroyNext:
							next->object.reset();
							return true;
						case Act::Move:
							self->on(!self->away);
							return true;
						case Act::TakeSession:
							if (!self->object->session())
								return false;
							self->object->setSession(nullptr);
							return true;
						case Act::CloseSession:
							if (!session)
								return false;
							session->close();
							return true;
						case Act::DestroySession:
							if (!session)
								return false;
							session.reset();
							return true;
					}
					return false;
				});
				const auto* own = element->object->metaObject();
				CHECK(QObject::connect(
				    element->object.get(), own->method(own->indexOfSignal(signal)),
				    element->actor.get(),
				    Actor::staticMetaObject.method(Actor::staticMetaObject.indexOfSlot("hear()"))));
				++handlers;
				all.push_back(std::move(element));
			}
	}
	int round = 0;
	const auto each = [&all, &round](const std::function<void(Element&)>& step) {
		for (std::size_t at = 0; at < all.size(); ++at)
			if (auto& element = *all[(at + std::size_t(round) * 29) % all.size()]; element.object)
				step(element);
	};
	// Of so many calls at once a session refuses most: after some rounds only
	// those with something still to do ask.
	const auto asks = [&round](const Element& element) {
		return round < 8 || (element.actor && !element.actor->acted());
	};
	const auto left = [&all] {
		return std::count_if(all.cbegin(), all.cend(), [](const auto& element) {
			return element->actor && !element->actor->acted();
		});
	};
	// Again and again: a session given to all, the device there, worked with,
	// about something else and back, the device gone in the middle, the session
	// gone. More patient after every round nobody acted in: a file is begun then.
	auto before = left();
	int idle = 0;
	for (; left() > 0 && taken.elapsed() < 120000; ++round) {
		const auto now = left();
		idle = now < before ? 0 : idle + 1;
		before = now;
		const int patience = 10 + std::min(idle * 15, 300);
		level = round % 3 == 1 ? 2000.0F : float(round);
		samples[0] = level;
		if (!session) {
			session = std::make_unique<ux::TelemetrySession>();
			session->setPort(int(device.listener.port()));
			session->setAllowChanges(true);
			session->setFieldInterval(20);
		}
		each([&](Element& element) {
			element.object->setSession(session.get());
		});
		each([](Element& element) {
			element.on(false);
		});
		if (session && !session->connected() && !session->connecting())
			(void)session->open();
		(void)await(
		    [&] {
			    return !session || (!session->connected() && !session->connecting()) ||
			           session->connected();
		    },
		    3000);
		QTest::qWait(patience);
		for (std::size_t step = 0; step < 3; ++step)
			each([&](Element& element) {
				if (step < element.kind->steps.size() && asks(element))
					element.kind->steps[step](*element.object, round);
			});
		QTest::qWait(patience);
		each([](Element& element) {
			element.on(true);
		});
		QTest::qWait(10);
		each([](Element& element) {
			element.on(false);
		});
		QTest::qWait(patience);
		if (round % 3 == 1)
			device.listener.disconnectClient();
		else if (round % 3 == 2)
			session.reset();
		QTest::qWait(10);
	}
	for (const auto& element : all)
		if (element->actor)
			check(element->actor->acted(), __LINE__,
			      element->name + QStringLiteral(" never acted"));
	// The session goes under those that are left.
	session.reset();
	QTest::qWait(60);
	each([&what](Element& element) {
		for (const char* property : {"available", "writable", "writing", "busy", "recording"})
			if (const auto value = element.object->property(property); value.isValid())
				check(!value.toBool(), __LINE__,
				      QStringLiteral("%1, %2, still says %3")
				          .arg(QLatin1String(element.kind->name), QLatin1String(what),
				               QLatin1String(property)));
		check(element.object->property("status").toInt() != int(ux::Status::Ok), __LINE__,
		      QStringLiteral("%1, %2, says it is well")
		          .arg(QLatin1String(element.kind->name), QLatin1String(what)));
		check(!element.object->session(), __LINE__,
		      QStringLiteral("%1, %2, still has a session")
		          .arg(QLatin1String(element.kind->name), QLatin1String(what)));
	});
	all.clear();
	QTest::qWait(30);
	std::fprintf(stderr, "%s: %u handlers acted in %d rounds, %lld ms\n", what, handlers, round,
	             taken.elapsed());
}

// The view of a plot, as far as a look into a recording knows it.
class View final : public QObject {
	Q_OBJECT
Q_SIGNALS:
	void drawn();
	void viewChanged();
};

// A recording and the looks into it, while it is written: the same contract, with
// a file and a recorder in the place of a session.
enum class End { DestroyIt, DestroyHistory, DestroyRecorder, TakeHistory, AnotherFile };

void historyLife(End end, const char* what, const QString& folder)
{
	QElapsedTimer taken;
	taken.start();
	Device device;
	ux::TelemetrySession session;
	session.setPort(int(device.listener.port()));
	CHECK(session.open() && await([&] { return session.connected(); }));
	struct Look {
		std::unique_ptr<ux::TelemetryHistory> history = std::make_unique<ux::TelemetryHistory>();
		std::unique_ptr<ux::TelemetryHistoryTraces> traces = std::make_unique<ux::TelemetryHistoryTraces>();
		std::unique_ptr<Actor> actor;
		QString name;
	};
	std::unique_ptr<ux::TelemetryRecorder> recorder;
	const auto file = QDir(folder).filePath(QStringLiteral("runs.sqlite"));
	std::vector<std::unique_ptr<Look>> all;
	const auto hear = [&](bool ofHistory, const QMetaObject& meta) {
		for (int at = QObject::staticMetaObject.methodCount(); at < meta.methodCount(); ++at)
			for (int coming = 1; meta.method(at).methodType() == QMetaMethod::Signal && coming <= 2; ++coming) {
				auto look = std::make_unique<Look>();
				auto* self = look.get();
				look->name = QStringLiteral("%1.%2 at its coming %3, %4")
				                 .arg(QLatin1String(meta.className()), QLatin1String(meta.method(at).methodSignature()))
				                 .arg(coming)
				                 .arg(QLatin1String(what));
				look->actor = std::make_unique<Actor>(coming, [self, ofHistory, end, &recorder] {
					switch (end) {
						case End::DestroyIt:
							if (ofHistory)
								self->history.reset();
							else
								self->traces.reset();
							return true;
						case End::DestroyHistory:
							self->history.reset();
							return true;
						case End::DestroyRecorder: {
							const bool there = bool(recorder);
							recorder.reset();
							return there;
						}
						case End::TakeHistory: self->traces->setHistory(nullptr); return true;
						case End::AnotherFile:
							if (!self->history)
								return false;
							self->history->setRecorder(nullptr);
							if (self->history)
								self->history->setFile(QStringLiteral("no recording.txt"));
							return true;
					}
					return false;
				});
				const QObject* heard = ofHistory ? static_cast<QObject*>(look->history.get()) : look->traces.get();
				CHECK(QObject::connect(heard, meta.method(at), look->actor.get(),
				                       Actor::staticMetaObject.method(Actor::staticMetaObject.indexOfSlot("hear()"))));
				all.push_back(std::move(look));
			}
	};
	hear(true, ux::TelemetryHistory::staticMetaObject);
	hear(false, ux::TelemetryHistoryTraces::staticMetaObject);
	const auto left = [&all] {
		return std::count_if(all.cbegin(), all.cend(), [](const auto& look) { return !look->actor->acted(); });
	};
	View view;
	const auto table = QDir(folder).filePath(QStringLiteral("readings.csv"));
	const std::array<std::function<void(Look&, int)>, 11> steps{
	    [&](Look& look, int) {
		    if (look.history)
			    look.history->setRecorder(recorder.get());
	    },
	    [&](Look& look, int) {
		    if (look.traces && look.history)
			    look.traces->setHistory(look.history.get());
	    },
	    [&](Look& look, int round) {
		    if (look.traces)
			    look.traces->setPaths({round % 2 ? QStringLiteral("m/Level") : QStringLiteral("m/Nothing")});
	    },
	    [&](Look& look, int round) {
		    if (look.traces)
			    look.traces->setView(round % 2 ? &view : nullptr);
	    },
	    [&](Look& look, int) {
		    if (look.history)
			    (void)look.history->saveValues(table);
	    },
	    [](Look& look, int) {
		    if (look.traces)
			    look.traces->countSavings();
	    },
	    [](Look& look, int) {
		    if (look.traces)
			    (void)look.traces->selectAllRuns();
	    },
	    [](Look& look, int) {
		    if (look.traces)
			    (void)look.traces->selectRun(0);
	    },
	    [](Look& look, int round) {
		    if (look.history && round % 4 == 3)
			    look.history->setRecorder(nullptr);
	    },
	    [](Look& look, int round) {
		    if (look.history && round % 4 == 3)
			    look.history->setFile(QStringLiteral("%1.sqlite").arg(round));
	    },
	    [](Look& look, int round) {
		    if (look.traces && round % 4 == 3)
			    look.traces->setHistory(nullptr);
	    },
	};
	// For as long as it gets on, not for a time: a handler that destroys the recorder leaves the next
	// one a new recording to wait for, and how long a file takes to be opened is the disk's affair.
	// Four rounds bring all there is; when nobody acted in 24, nobody will.
	int round = 0, idle = 0;
	for (auto before = left(); before > 0 && idle < 24; ++round) {
		if (!recorder) {
			recorder = std::make_unique<ux::TelemetryRecorder>();
			recorder->setFile(file);
			recorder->setPaths({QStringLiteral("m/Level")});
			recorder->setInterval(20);
			recorder->setSession(&session);
			recorder->setActive(true);
		}
		(void)await([&] { return !recorder || recorder->recording(); }, 5000);
		for (std::size_t step = 0; step < steps.size(); ++step) {
			// What was asked of the file has come before it is taken away: thirty readers at once under the
			// sanitizers take longer for it than the steps, and nothing was ever listed.
			if (step + 3 == steps.size())
				(void)await([&] { return std::none_of(all.cbegin(), all.cend(), [](const auto& look) { return look->traces && look->traces->busy(); }); }, 10000);
			for (auto& look : all)
				steps[step](*look, round);
			// What follows a run looks at it twice a second.
			QTest::qWait(step == 2 && round % 2 ? 700 : 40);
			Q_EMIT view.viewChanged();
		}
		const auto now = left();
		idle = now < before ? 0 : idle + 1;
		before = now;
	}
	if (left())
		std::fprintf(stderr, "a recording, %s: %d handlers left after %d rounds, %lld ms; connected %d '%s'; recorder %d, recording %d, saved %.0f, '%s'; the file is %lld bytes\n",
		             what, int(left()), round, taken.elapsed(), session.connected(), qPrintable(session.problem()), bool(recorder),
		             recorder && recorder->recording(), recorder ? recorder->saved() : 0., recorder ? qPrintable(recorder->problem()) : "",
		             QFileInfo(file).size());
	for (const auto& look : all)
		check(look->actor->acted(), __LINE__, look->name + QStringLiteral(" never acted"));
	recorder.reset();
	for (auto& look : all)
		look->history.reset();
	QTest::qWait(100);
	for (const auto& look : all)
		if (look->traces)
			check(!look->traces->history() && !look->traces->hasDatabase() && !look->traces->writing(), __LINE__,
			      look->name + QStringLiteral(" still shows a file"));
	std::fprintf(stderr, "a recording, %s: %zu handlers acted in %d rounds, %lld ms\n", what, all.size(), round, taken.elapsed());
}

// A link that cannot be opened, as a SerialLink is with no port named.
class ClosedLink : public ux::TelemetryLink {
	Q_OBJECT
public:
	QString label() const override
	{
		return {};
	}
	QString problem() const override
	{
		return QStringLiteral("No port is named.");
	}
	std::unique_ptr<telemetry::integration::qt::SessionTransport> transport() const override
	{
		return {};
	}
};

// The session's own signals, each at its first three comings in a session of its
// own, with one of every element over it.
void sessionLife()
{
	enum class Then {
		Destroy,
		Close,
		Open
	};
	const auto* meta = &ux::TelemetrySession::staticMetaObject;
	unsigned sessions = 0;
	QElapsedTimer taken;
	taken.start();
	for (int at = QObject::staticMetaObject.methodCount(); at < meta->methodCount(); ++at) {
		if (meta->method(at).methodType() != QMetaMethod::Signal)
			continue;
		for (const auto end : {Then::Destroy, Then::Close, Then::Open})
			for (int coming = 1; coming <= 3; ++coming) {
				Device device;
				ClosedLink link;
				auto session = std::make_unique<ux::TelemetrySession>();
				Actor actor(coming, [&session, end] {
					switch (end) {
						case Then::Destroy:
							session.reset();
							break;
						case Then::Close:
							session->close();
							break;
						case Then::Open:
							(void)session->open();
							break;
					}
					return true;
				});
				CHECK(QObject::connect(
				    session.get(), meta->method(at), &actor,
				    Actor::staticMetaObject.method(Actor::staticMetaObject.indexOfSlot("hear()"))));
				ux::TelemetryField field;
				ux::TelemetryArray array;
				ux::TelemetryCommand command;
				ux::TelemetryTraces traces;
				field.setPath(QStringLiteral("m/Level"));
				array.setPath(QStringLiteral("m/Samples"));
				command.setPath(QStringLiteral("m/Reset"));
				// One the device does not have, for the session to tell of (missing).
				traces.setPaths({QStringLiteral("m/Level"), QStringLiteral("m/Nowhere")});
				for (ux::SessionElement* element :
				     std::initializer_list<ux::SessionElement*>{&field, &array, &command, &traces})
					element->setSession(session.get());
				// A link that cannot be opened, then no port: open() says why not.
				const std::array<std::function<void()>, 22> steps{
				    // Types this program has not, and none again.
				    [&] {
					    session->setTypes(QStringLiteral("nobody"));
				    },
				    [&] {
					    session->setTypes({});
				    },
				    [&] {
					    session->setLink(&link);
				    },
				    [&] {
					    (void)session->open();
				    },
				    [&] {
					    session->setLink(nullptr);
				    },
				    [&] {
					    session->setLink(&link);
				    },
				    [&] {
					    session->setLink(nullptr);
				    },
				    [&] {
					    session->setPort(0);
				    },
				    [&] {
					    session->setHost(QStringLiteral(" 127.0.0.1"));
				    },
				    [&] {
					    (void)session->open();
				    },
				    [&] {
					    session->setPort(int(device.listener.port()));
				    },
				    [&] {
					    session->setHost(QStringLiteral("127.0.0.1"));
				    },
				    [&] {
					    session->setAutoConnect(true);
				    },
				    [&] {
					    session->setReconnectInterval(5000);
				    },
				    [&] {
					    session->setReconnect(ux::TelemetrySession::WhileRecording);
				    },
				    [&] {
					    session->setFieldInterval(20);
				    },
				    [&] {
					    session->setWatchPaths({QStringLiteral("m")});
				    },
				    [&] {
					    (void)session->open();
				    },
				    [&] {
					    (void)await(
					        [&] {
						        return !session || !session->deviceName().isEmpty() ||
						               (!session->connected() && !session->connecting());
					        },
					        3000);
					    if (session)
						    session->setAllowChanges(true);
				    },
				    [&] {
					    (void)field.write(2);
				    },
				    [&] {
					    (void)command.execute();
				    },
				    [&] {
					    device.listener.disconnectClient();
				    },
				};
				for (const auto& step : steps) {
					if (!session)
						break;
					step();
					QTest::qWait(8);
				}
				if (session)
					session->close();
				QTest::qWait(8);
				session.reset();
				QTest::qWait(8);
				CHECK(!field.available() && !field.writable() && !field.writing() &&
				      !array.available() && !command.available() && !command.busy());
				CHECK(!field.session() && !array.session() && !command.session() &&
				      !traces.session());
				// Some come once only: the address is set once, say.
				check(coming > 1 || actor.acted(), __LINE__,
				      QStringLiteral("the session's %1 never came")
				          .arg(QLatin1String(meta->method(at).methodSignature())));
				++sessions;
			}
	}
	std::fprintf(stderr, "the session's own signals: %u sessions, %lld ms\n", sessions,
	             taken.elapsed());
}
} // namespace

int main(int argc, char** argv)
{
	qInstallMessageHandler(messages);
	QGuiApplication application(argc, argv);
	QTemporaryDir folder;
	CHECK(folder.isValid());
	int part = 0;
	for (const auto& [act, what] : std::array<std::pair<Act, const char*>, 6>{
	         {{Act::Destroy, "destroyed"},
	          {Act::DestroyNext, "the next one destroyed"},
	          {Act::Move, "moved to another path"},
	          {Act::TakeSession, "its session taken away"},
	          {Act::CloseSession, "the session closed"},
	          {Act::DestroySession, "the session destroyed"}}}) {
		const auto own = folder.filePath(QString::number(++part));
		CHECK(QDir().mkpath(own));
		life(act, what, own);
	}
	for (const auto& [end, what] :
	     std::array<std::pair<End, const char*>, 5>{{{End::DestroyIt, "destroyed"},
	                                                  {End::DestroyHistory, "the history destroyed"},
	                                                  {End::DestroyRecorder, "the recorder destroyed"},
	                                                  {End::TakeHistory, "the history taken away"},
	                                                  {End::AnotherFile, "another file"}}}) {
		const auto own = folder.filePath(QString::number(++part));
		CHECK(QDir().mkpath(own));
		historyLife(end, what, own);
	}
	sessionLife();
	std::printf("Qml life checks=%u acted=%u warnings=%u\n", checks, acted, warnings);
	return warnings == 0 ? 0 : 1;
}

#include "main.moc"
