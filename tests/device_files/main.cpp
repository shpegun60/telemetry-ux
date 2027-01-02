// The Device files models over a real session and the native TCP server:
// the tree of the device's paths, marks and selection, downloads written
// exactly, cancel, a model destroyed mid-download, and a files-only device. MIT.
#include <Telemetry/UX/DeviceBytes.hpp>
#include <Telemetry/UX/EventLog.hpp>
#include <Telemetry/UX/SessionProblems.hpp>
#include <Telemetry/UX/DeviceFileTransfers.hpp>
#include <Telemetry/UX/DeviceFilesModel.hpp>
#include <Telemetry/UX/DescriptorContent.hpp>
#include <Telemetry/UX/DeviceFileLive.hpp>
#include <Telemetry/UX/ValuesContent.hpp>
#include <Telemetry/UX/CapabilityContent.hpp>
#include <Telemetry/UX/JsonContent.hpp>
#include <Telemetry/UX/FileContent.hpp>
#include <Telemetry/UX/FileTextModels.hpp>
#include <Telemetry/UX/TelemetryCodecs.hpp>
#include <Telemetry/UX/FileStatusWords.hpp>
#include <Telemetry/UX/Wording.hpp>
#include "../support/Capitals.hpp"
#include "../support/UndoKinds.hpp"
#include <integration/qt/DeviceListener.hpp>
#include <integration/tcp/DeviceServer.hpp>
#include <integration/tcp/Server.hpp>
#include <integration/telemetry/v3/IdentityFile.hpp>
#include <integration/telemetry/v3/ValuesFile.hpp>
#include <resource/BytesFile.hpp>
#include <telemetry/descriptor/Descriptor.hpp>
#include <telemetry/descriptor/Format.hpp>
#include <QtCore/QSet>
#include <QtCore/QRegularExpression>
#include <wire/BatchWire.hpp>
#include <wire/IdentityWire.hpp>
#include <wire/ReadManyWire.hpp>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QDynamicPropertyChangeEvent>
#include <QLocale>
#include <QPointer>
#include <QPersistentModelIndex>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUrl>
#include <QEventLoop>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>
namespace qt = telemetry::integration::qt;
namespace tcp = telemetry::integration::tcp;
using telemetry::ux::DeviceFilesModel;
using telemetry::ux::DeviceFileTransfers;

namespace {
unsigned checks = 0;

void check(bool ok, int line)
{
	++checks;
	if (!ok) {
		std::fprintf(stderr, "Device files UX check %u failed at line %d\n", checks, line);
		std::exit(1);
	}
}

#define CHECK(...) check(bool(__VA_ARGS__), __LINE__)

// Runs the event loop as a program does: it waits for the next event rather
// than sleeping. A sleep between passes costs a whole Windows timer quantum
// (about 15.6 ms) per pass and made the 4100-file list measure the loop, not
// the session. A precise 5 ms timer keeps the wait bounded.
bool await(const std::function<bool()>& done, int milliseconds = 15000)
{
	QElapsedTimer deadline;
	deadline.start();
	QTimer wake;
	wake.setTimerType(Qt::PreciseTimer);
	wake.start(5);
	while (!done() && deadline.elapsed() < milliseconds)
		QCoreApplication::processEvents(QEventLoop::WaitForMoreEvents);
	return done();
}

struct Device {
	std::uint32_t value = 42;

	std::uint32_t read() noexcept
	{
		return value;
	}
} device;

constexpr telemetry::Model model{
    telemetry::group("test",
        telemetry::field<&Device::read>("Value", device))};
constexpr telemetry::descriptor::Descriptor descriptor{model};
constexpr auto packed = telemetry::descriptor::packDescriptor<descriptor>();

std::array<std::byte, 300> eventsBytes{};
std::array<std::byte, 300000> largeBytes{};
std::array<std::byte, 40> settingsBytes{};
const resource::BytesFile descriptorFile{packed};
const resource::BytesFile eventsFile{eventsBytes};
const resource::BytesFile largeFile{largeBytes};
const resource::BytesFile settingsFile{settingsBytes};
const auto withDescriptor = resource::filesystem(
    resource::file("/telemetry/descriptor.bin", descriptorFile), resource::file("/logs/events.csv", eventsFile),
    resource::file("/logs/large.bin", largeFile), resource::file("/cfg/settings.csv", settingsFile));
const auto withoutDescriptor =
    resource::filesystem(resource::file("/logs/events.csv", eventsFile), resource::file("/cfg/settings.csv", settingsFile));
// A model with the shapes a value can take: 64 bits, a struct with an enum, an array.
enum class Mode : std::uint8_t {
	Idle,
	Run
};

struct Pair {
	float voltage;
	Mode mode;
};

struct Rich {
	std::uint64_t big = 18446744073709551615ull;
	Pair pair{230.5f, Mode::Run};
	std::array<std::int16_t, 3> samples{-1, 0, 2};

	std::uint64_t readBig() noexcept
	{
		return big;
	}

	Pair readPair() noexcept
	{
		return pair;
	}

	std::array<std::int16_t, 3> readSamples() noexcept
	{
		return samples;
	}
} rich;

constexpr telemetry::Model richModel{
    telemetry::group("rich",
        telemetry::field<&Rich::readBig>("Big", rich),
        telemetry::field<&Rich::readPair>("Pair", rich),
        telemetry::field<&Rich::readSamples>("Samples", rich))};
constexpr telemetry::descriptor::Descriptor richDescriptor{richModel};
constexpr auto richPacked = telemetry::descriptor::packDescriptor<richDescriptor>();
alignas(32) std::array<std::byte, richModel.maxScratch() + 1> richScratch{};
telemetry::Workspace richWorkspace{richScratch};
const resource::telemetry::v3::ValuesFile richValues{richDescriptor, richWorkspace};

// A value that declares its range and unit beside one that declares
// nothing (VL-3): the Viewer's TSV gains a unit column only for the first.
float limitedVolts = 312.4f;
std::uint16_t limitedCount = 3;
constexpr telemetry::Model limitedModel{
    telemetry::group("lim", telemetry::field("Volts", limitedVolts).range(0, 300).unit("V"),
                     telemetry::field("Count", limitedCount))};
constexpr telemetry::descriptor::Descriptor limitedDescriptor{limitedModel};
constexpr auto limitedPacked = telemetry::descriptor::packDescriptor<limitedDescriptor>();
alignas(32) std::array<std::byte, limitedModel.maxScratch() + 1> limitedScratch{};
telemetry::Workspace limitedWorkspace{limitedScratch};
const resource::telemetry::v3::ValuesFile limitedValues{limitedDescriptor, limitedWorkspace};

// Everything a descriptor can say of a value (DV-2): a range, a unit, a step
// and a default on a Field and on a type's members, an enum's values, an array
// of structs, a Command's arguments, a Service's request and its reply.
struct Channel {
	float gain = 1.0f;
	Mode mode = Mode::Run;
};

struct Setup {
	std::uint32_t rateHz = 1000;
	std::array<Channel, 3> channels{};
};

struct Reading {
	float voltage = 0;
	std::array<Channel, 2> used{};
};
} // namespace

template<>
struct telemetry::reflection::TypeReflection<Channel> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::range("gain", 0.0, 10.0), telemetry::unit("gain", "V/V"),
	                            telemetry::step("gain", 0.25), telemetry::defaults());
};

template<>
struct telemetry::reflection::TypeReflection<Setup> {
	static constexpr auto limits = telemetry::memberLimits(
	    telemetry::range("rateHz", 100, 10000), telemetry::unit("rateHz", "Hz"), telemetry::defaults("rateHz"));
};

template<>
struct telemetry::reflection::TypeReflection<Reading> {
	static constexpr auto limits =
	    telemetry::memberLimits(telemetry::range("voltage", 0.0, 300.0), telemetry::unit("voltage", "V"));
};

namespace {
struct Declared {
	Setup setup{};

	Setup readSetup() noexcept
	{
		return setup;
	}

	void apply(Channel channel) noexcept
	{
		setup.channels[0] = channel;
	}

	Reading measure(Channel channel) noexcept
	{
		return {channel.gain, {}};
	}

	Reading latest() noexcept
	{
		return {};
	}
} declared;

float declaredVolts = 230.0f;
constexpr telemetry::Model declaredModel{
    telemetry::group("facts",
        telemetry::field("Volts", declaredVolts).range(0, 300).unit("V").defaultValue(230).step(0.5),
        telemetry::field<&Declared::readSetup>("Setup", declared),
        telemetry::command<&Declared::apply>("Apply", declared),
        telemetry::service<&Declared::measure>("Measure", declared),
        telemetry::service<&Declared::latest>("Latest", declared))};
constexpr telemetry::descriptor::Descriptor declaredDescriptor{declaredModel};
constexpr auto declaredPacked = telemetry::descriptor::packDescriptor<declaredDescriptor>();

// Groups that nest (DV-1), a group's own Field named before its subgroup.
struct Nest {
	float volts = 231.5f;
	std::uint32_t mode = 7;
	std::uint16_t count = 3;

	float readVolts() noexcept
	{
		return volts;
	}

	std::uint32_t readMode() noexcept
	{
		return mode;
	}

	std::uint16_t readCount() noexcept
	{
		return count;
	}
} nest;

constexpr telemetry::Model nestModel{
    telemetry::group("plant",
        telemetry::field<&Nest::readMode>("Mode", nest),
        telemetry::group("meter",
            telemetry::field<&Nest::readVolts>("Volts", nest),
            telemetry::field<&Rich::readPair>("Pair", rich))),
    telemetry::group("aux", telemetry::field<&Nest::readCount>("Count", nest))};
constexpr telemetry::descriptor::Descriptor nestDescriptor{nestModel};
constexpr auto nestPacked = telemetry::descriptor::packDescriptor<nestDescriptor>();
alignas(32) std::array<std::byte, nestModel.maxScratch() + 1> nestScratch{};
telemetry::Workspace nestWorkspace{nestScratch};
const resource::telemetry::v3::ValuesFile nestValues{nestDescriptor, nestWorkspace};

// Names "w000", "w001", ... for a table made from a pack: each one a whole array.
template<std::size_t Count>
struct Names {
	char text[Count][5]{};

	constexpr explicit Names(char prefix)
	{
		for (std::size_t i = 0; i < Count; ++i) {
			text[i][0] = prefix;
			text[i][1] = static_cast<char>('0' + i / 100 % 10);
			text[i][2] = static_cast<char>('0' + i / 10 % 10);
			text[i][3] = static_cast<char>('0' + i % 10);
		}
	}
};

// Arrays longer than a step of the tree, of numbers and of structs.
struct Wide {
	std::array<std::uint16_t, 600> counts{};
	std::array<Pair, 300> pairs{};

	std::array<std::uint16_t, 600> readCounts() noexcept
	{
		return counts;
	}

	std::array<Pair, 300> readPairs() noexcept
	{
		return pairs;
	}
} wide;

constexpr telemetry::Model wideModel{
    telemetry::group("wide",
        telemetry::field<&Wide::readCounts>("Counts", wide),
        telemetry::field<&Wide::readPairs>("Pairs", wide))};
constexpr telemetry::descriptor::Descriptor wideDescriptor{wideModel};
constexpr auto widePacked = telemetry::descriptor::packDescriptor<wideDescriptor>();
alignas(32) std::array<std::byte, wideModel.maxScratch() + 1> wideScratch{};
telemetry::Workspace wideWorkspace{wideScratch};
const resource::telemetry::v3::ValuesFile wideValues{wideDescriptor, wideWorkspace};

// The most elements an array may have (Limits::maxArrayElements): 256 ranges.
struct Long {
	std::array<std::uint8_t, 65536> bytes{};

	std::array<std::uint8_t, 65536> readBytes() noexcept
	{
		return bytes;
	}
} longest;

constexpr telemetry::Model longModel{
    telemetry::group("long",
        telemetry::field<&Long::readBytes>("Bytes", longest))};
constexpr telemetry::descriptor::Descriptor longDescriptor{longModel};
constexpr auto longPacked = telemetry::descriptor::packDescriptor<longDescriptor>();
alignas(32) std::array<std::byte, longModel.maxScratch() + 1> longScratch{};
telemetry::Workspace longWorkspace{longScratch};
const resource::telemetry::v3::ValuesFile longValues{longDescriptor, longWorkspace};

// Types that nest seven deep, four members at each level: 54 612 rows below
// each of twenty endpoints, had the tree made them all at once.
struct DeepLeaf {
	float x, y;
};
struct Deep6 {
	DeepLeaf a, b, c, d;
};
struct Deep5 {
	Deep6 a, b, c, d;
};
struct Deep4 {
	Deep5 a, b, c, d;
};
struct Deep3 {
	Deep4 a, b, c, d;
};
struct Deep2 {
	Deep3 a, b, c, d;
};
struct Deep1 {
	Deep2 a, b, c, d;
};
struct Deep0 {
	Deep1 a, b, c, d;
};

// Never read: only its type goes into the descriptor.
Deep0 readDeep() noexcept
{
	return {};
}

constexpr Names<20> deepNames{'d'};
template<std::size_t... I>
constexpr auto deepGroup(std::index_sequence<I...>)
{
	return telemetry::group("deep", telemetry::field<&readDeep>(deepNames.text[I])...);
}
constexpr telemetry::Model deepModel{deepGroup(std::make_index_sequence<20>{})};
constexpr telemetry::descriptor::Descriptor deepDescriptor{deepModel};
constexpr auto deepPacked = telemetry::descriptor::packDescriptor<deepDescriptor>();

// Ten megabytes of values: 160 Fields of 16 000 floats. Each token stays
// under a READ's 65 535 bytes, as a device that serves the file must keep it.
constexpr std::size_t waveCount = 160;
constexpr std::size_t waveLength = 16000;
std::array<std::array<float, waveLength>, waveCount> waves{};

template<std::size_t I>
std::array<float, waveLength> readWave() noexcept
{
	return waves[I];
}

constexpr Names<waveCount> waveNames{'w'};
template<std::size_t... I>
constexpr auto waveGroup(std::index_sequence<I...>)
{
	return telemetry::group("waves", telemetry::field<&readWave<I>>(waveNames.text[I])...);
}
constexpr telemetry::Model waveModel{waveGroup(std::make_index_sequence<waveCount>{})};
constexpr telemetry::descriptor::Descriptor waveDescriptor{waveModel};
constexpr auto wavePacked = telemetry::descriptor::packDescriptor<waveDescriptor>();
alignas(32) std::array<std::byte, waveModel.maxScratch() + 1> waveScratch{};
telemetry::Workspace waveWorkspace{waveScratch};
const resource::telemetry::v3::ValuesFile waveValues{waveDescriptor, waveWorkspace};

// A whole values file, as a host reads it in pieces of a READ's size (or
// larger, for a token no READ could carry).
template<class File>
QByteArray readWhole(const File& file, std::size_t pieceBytes = 65535)
{
	QByteArray bytes;
	std::vector<std::byte> piece(pieceBytes);
	resource::Cursor cursor = 0;
	for (int guard = 0; guard < 100000; ++guard) {
		const auto result = file.read(cursor, piece);
		CHECK(result.status == resource::Status::Ok);
		bytes.append(reinterpret_cast<const char*>(piece.data()), static_cast<qsizetype>(result.written));
		cursor = result.next;
		if (result.eof)
			return bytes;
	}
	CHECK(false);
	return bytes;
}

template<std::size_t N>
QByteArray bytesOf(const std::array<std::byte, N>& packedDescriptor)
{
	return QByteArray(reinterpret_cast<const char*>(packedDescriptor.data()), static_cast<qsizetype>(N));
}

// values.bin as the device serves it: every Field's value at each read.
alignas(32) std::array<std::byte, model.maxScratch() + 1> valuesScratch{};
telemetry::Workspace valuesWorkspace{valuesScratch};
const resource::telemetry::v3::ValuesFile valuesFile{descriptor, valuesWorkspace};
// Two units of the same firmware, told apart by their identities, and one with none.
resource::telemetry::v3::IdentityFile unitA, unitB;
const auto withValues = resource::filesystem(resource::file("/telemetry/descriptor.bin", descriptorFile),
                                             resource::file(telemetry::protocol::identity::path, unitA),
                                             resource::file("/telemetry/values.bin", valuesFile));
const auto otherUnit = resource::filesystem(resource::file("/telemetry/descriptor.bin", descriptorFile),
                                            resource::file(telemetry::protocol::identity::path, unitB),
                                            resource::file("/telemetry/values.bin", valuesFile));
const auto anonymousUnit = resource::filesystem(resource::file("/telemetry/descriptor.bin", descriptorFile),
                                                resource::file("/telemetry/values.bin", valuesFile));

class Peer {
public:
	QTcpServer listener;
	QPointer<QTcpSocket> socket;
	std::unique_ptr<tcp::Server> server;
	alignas(32) std::array<std::byte, model.maxScratch()> scratch{};
	telemetry::Workspace workspace{scratch};
	std::array<std::byte, 4096> rx{}, tx{};
	QByteArray pending;
	// A device that keeps its answer back: requests stay unread in the socket
	// until read() is called with hold off.
	bool hold = false;
	// A device made later: it refuses a file with this number where the file here says InternalError.
	char number = 0;

	explicit Peer(resource::FileSystemView table)
	{
		CHECK(listener.listen(QHostAddress::LocalHost, 0));
		QObject::connect(&listener, &QTcpServer::newConnection, &listener, [this, table] {
			auto* candidate = listener.nextPendingConnection();
			socket = candidate;
			pending.clear();
			server = std::make_unique<tcp::Server>(model.view(), workspace, table, rx, tx);
			QObject::connect(candidate, &QTcpSocket::readyRead, &listener, [this, candidate] {
				if (socket == candidate)
					read();
			});
		});
	}

	~Peer()
	{
		if (socket) {
			QObject::disconnect(socket, nullptr, &listener, nullptr);
			socket->abort();
		}
	}

	void read()
	{
		if (hold)
			return;
		pending += socket->readAll();
		while (!pending.isEmpty()) {
			const auto result = server->receive({reinterpret_cast<const std::byte*>(pending.constData()),
			                                     static_cast<std::size_t>(pending.size())});
			pending.remove(0, static_cast<qsizetype>(result.consumed));
			if (result.status == tcp::Status::NeedMore)
				break;
			const auto reply = server->reply();
			QByteArray bytes(reinterpret_cast<const char*>(reply.data()), static_cast<qsizetype>(reply.size()));
			if (number && bytes.startsWith(char(resource::Status::InternalError)))
				bytes[0] = number;
			socket->write(bytes);
			server->releaseReply();
		}
	}
};

bool sameBytes(const QString& path, const auto& expected)
{
	QFile file(path);
	if (!file.open(QIODevice::ReadOnly))
		return false;
	const auto bytes = file.readAll();
	return bytes.size() == static_cast<qsizetype>(expected.size()) &&
	       std::equal(expected.begin(), expected.end(), reinterpret_cast<const std::byte*>(bytes.constData()));
}

QModelIndex child(const DeviceFilesModel& files, const QModelIndex& parent, const QString& name)
{
	for (int row = 0; row < files.rowCount(parent); ++row) {
		const auto at = files.index(row, 0, parent);
		if (files.data(at, DeviceFilesModel::NameRole).toString() == name)
			return at;
	}
	return {};
}

// A device's writable file of N bytes: pieces staged, applied at the final
// one; saved on SAVE when Savable, at once. It may refuse content that
// begins with 0xFF, or keep the first byte its own way.
template<std::size_t N, bool Savable>
struct Store {
	std::array<std::byte, N> bytes{};
	std::array<std::byte, N> incoming{};
	std::size_t taken = 0;
	unsigned applied = 0, saves = 0;
	// The pieces of the last write, and the largest of them.
	std::size_t pieces = 0, largest = 0;
	bool guarded = false, ownFirstByte = false;
	// What it says to a piece from here on, and to so many readings.
	resource::Status refusal = resource::Status::Ok;
	std::size_t refusesFrom = 0;
	mutable int busy = 0;
	resource::Status busySays = resource::Status::Busy;
	// Called as a WRITE reaches the file, before its reply: the request is in flight.
	std::function<void()> onWrite;

	[[nodiscard]] resource::FileSize size() const noexcept
	{
		return N;
	}

	[[nodiscard]] resource::ReadResult read(resource::Cursor cursor, resource::Output output) const noexcept
	{
		if (busy > 0) {
			--busy;
			return {busySays, cursor};
		}
		return resource::BytesFile{bytes}.read(cursor, output);
	}

	[[nodiscard]] resource::WriteResult write(resource::Cursor cursor, resource::Input in, bool final) noexcept
	{
		if (onWrite)
			onWrite();
		if (refusal != resource::Status::Ok && cursor >= refusesFrom)
			return {refusal, cursor};
		if (cursor == 0)
			taken = pieces = largest = 0;
		++pieces;
		largest = (std::max)(largest, in.size());
		if (cursor != taken || in.size() > N - taken)
			return {resource::Status::InvalidCursor, cursor};
		std::copy(in.begin(), in.end(), incoming.begin() + static_cast<std::ptrdiff_t>(taken));
		taken += in.size();
		if (!final)
			return {resource::Status::Ok, taken, static_cast<std::uint32_t>(in.size())};
		if (taken != N || (guarded && incoming[0] == std::byte{0xff}))
			return {resource::Status::InvalidData, cursor};
		bytes = incoming;
		if (ownFirstByte)
			bytes[0] = std::byte{'#'};
		++applied;
		taken = 0;
		return {resource::Status::Ok, N, static_cast<std::uint32_t>(in.size()), true};
	}

	[[nodiscard]] resource::SaveResult save(resource::Cursor cursor) noexcept
	    requires Savable
	{
		++saves;
		return {resource::Status::Ok, cursor, true};
	}
};

Store<16, true> keptStore;
Store<16, false> unkeptStore;
Store<65536, true> bigStore;
std::array<std::byte, 16> fixedBytes{};
const resource::BytesFile fixedFile{fixedBytes};
const auto writable = resource::filesystem(
    resource::file("/telemetry/descriptor.bin", descriptorFile), resource::file("/cfg/kept.bin", keptStore),
    resource::file("/cfg/unkept.bin", unkeptStore), resource::file("/cfg/big.bin", bigStore),
    resource::file("/cfg/fixed.bin", fixedFile));

// Waits for the row's download to end and returns its state.
DeviceFileTransfers::State ended(DeviceFileTransfers& transfers, int row)
{
	await([&] {
		return !transfers.data(transfers.index(row), DeviceFileTransfers::ActiveRole).toBool();
	});
	const auto state = static_cast<DeviceFileTransfers::State>(
	    transfers.data(transfers.index(row), DeviceFileTransfers::StateRole).toInt());
	std::fprintf(stderr, "download %d ended: state %d, %s\n", row, static_cast<int>(state),
	             qPrintable(transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString()));
	return state;
}

void tree(qt::ConnectionSession& session, DeviceFilesModel& files)
{
	CHECK(files.available() && files.fileCount() == 4 && files.problem().isEmpty());
	CHECK(files.rowCount() == 3); // telemetry, logs, cfg: the device's order
	const auto telemetryFolder = files.index(0, 0);
	const auto logs = files.index(1, 0);
	CHECK(files.data(telemetryFolder, DeviceFilesModel::NameRole).toString() == QStringLiteral("telemetry"));
	CHECK(files.data(logs, DeviceFilesModel::IsFolderRole).toBool() &&
	      files.data(logs, DeviceFilesModel::FileCountRole).toInt() == 2);
	const auto events = child(files, logs, QStringLiteral("events.csv"));
	CHECK(events.isValid() && files.parent(events) == logs);
	CHECK(files.data(events, DeviceFilesModel::PathRole).toString() == QStringLiteral("/logs/events.csv"));
	CHECK(files.data(events, DeviceFilesModel::SizeTextRole).toString() == QStringLiteral("300\u00a0B"));
	CHECK(files.data(events, DeviceFilesModel::AccessTextRole).toString() == QStringLiteral("read"));
	// The device's names are kept exactly, the descriptor included.
	CHECK(child(files, telemetryFolder, QStringLiteral("descriptor.bin")).isValid());

	// The selection holds files; a folder stands for its files and is never
	// selected itself. Each call says what moved once.
	int changes = 0;
	QList<QModelIndex> moved;
	const auto counter = QObject::connect(&files, &DeviceFilesModel::selectionChanged, [&] { ++changes; });
	const auto mover = QObject::connect(&files, &QAbstractItemModel::dataChanged,
	                                    [&](const QModelIndex& from, const QModelIndex&) { moved << from; });
	files.select(logs, true);
	CHECK(changes == 1 && files.selectedCount() == 2 &&
	      files.selectedBytes() == static_cast<qulonglong>(eventsBytes.size() + largeBytes.size()));
	// Both files and their folder, each once; nothing else.
	CHECK(moved.size() == 3 && moved.contains(logs) && moved.contains(events));
	CHECK(!files.data(logs, DeviceFilesModel::IsSelectedRole).toBool() &&
	      files.data(logs, DeviceFilesModel::SelectedInsideRole).toInt() == 2 &&
	      files.data(logs, DeviceFilesModel::ReadableInsideRole).toInt() == 2);
	CHECK(files.isSelected(logs) && files.data(events, DeviceFilesModel::IsSelectedRole).toBool());
	const auto large = child(files, logs, QStringLiteral("large.bin"));
	files.toggleSelected(large);
	CHECK(changes == 2 && !files.isSelected(logs) &&
	      files.data(logs, DeviceFilesModel::SelectedInsideRole).toInt() == 1);
	CHECK(files.selectedPaths() == QStringList{QStringLiteral("/logs/events.csv")});
	const auto selected = files.selectedFiles();
	CHECK(selected.size() == 1 &&
	      selected[0].toMap().value(QStringLiteral("path")).toString() == QStringLiteral("/logs/events.csv"));
	// A folder with some of its files selected selects them all; with all of
	// them selected it clears them.
	files.toggleSelected(logs);
	CHECK(files.selectedCount() == 2);
	files.toggleSelected(logs);
	CHECK(files.selectedCount() == 0);
	// That row alone, then several rows at once, added or not.
	const auto settings = files.indexOfPath(QStringLiteral("/cfg/settings.csv"));
	files.selectOnly(events);
	files.selectOnly(settings);
	CHECK(files.selectedPaths() == QStringList{QStringLiteral("/cfg/settings.csv")});
	moved.clear();
	const int before = changes;
	files.selectOnly(settings);
	CHECK(changes == before && moved.isEmpty());
	files.selectIndexes(QVariantList{QVariant::fromValue(events), QVariant::fromValue(large)}, true);
	CHECK(files.selectedCount() == 3);
	files.selectIndexes(QVariantList{QVariant::fromValue(files.index(2, 0))});
	CHECK(files.selectedPaths() == QStringList{QStringLiteral("/cfg/settings.csv")});
	files.selectAll();
	CHECK(files.selectedCount() == files.fileCount() && files.selectedReadable() == files.fileCount());
	files.clearSelection();
	CHECK(files.selectedCount() == 0);
	// The wrappers kept for hosts written against the marks.
	files.markAll(true);
	CHECK(files.selectedCount() == files.fileCount() && files.selection().size() == files.fileCount());
	files.markAll(false);
	CHECK(files.selectedCount() == 0);
	QObject::disconnect(counter);
	QObject::disconnect(mover);
	// None selected: the current file.
	const auto current = files.selectedFiles(events);
	CHECK(current.size() == 1 && current[0].toMap().value(QStringLiteral("fileIndex")).toInt() == 1);
	CHECK(settings.isValid());
	// A folder is found by its path too: a Shift range's anchor may be one.
	CHECK(files.indexOfPath(QStringLiteral("/logs")) == logs && !files.indexOfPath(QStringLiteral("/nope")).isValid());

	// What each file is, for its icon, and its access in three letters.
	const auto kindOf = [&](const QModelIndex& index) { return files.data(index, DeviceFilesModel::KindRole).toString(); };
	const auto wordsOf = [&](const QModelIndex& index) {
		return files.data(index, DeviceFilesModel::KindTextRole).toString();
	};
	const auto descriptorFile = child(files, telemetryFolder, QStringLiteral("descriptor.bin"));
	CHECK(kindOf(descriptorFile) == QStringLiteral("descriptor") && wordsOf(descriptorFile) == QStringLiteral("Descriptor") &&
	      files.data(descriptorFile, DeviceFilesModel::ProgramFileRole).toBool());
	CHECK(kindOf(events) == QStringLiteral("table") && wordsOf(events) == QStringLiteral("CSV") &&
	      !files.data(events, DeviceFilesModel::ProgramFileRole).toBool());
	CHECK(kindOf(large) == QStringLiteral("binary") && wordsOf(large) == QStringLiteral("Binary"));
	CHECK(kindOf(logs) == QStringLiteral("folder") && wordsOf(logs) == QStringLiteral("2 files") &&
	      files.data(logs, DeviceFilesModel::AccessMarkRole).toString().isEmpty());
	// The device's own words, as three letters: events.csv can be read only.
	CHECK(files.data(events, DeviceFilesModel::AccessTextRole).toString() == QStringLiteral("read") &&
	      files.data(events, DeviceFilesModel::AccessMarkRole).toString() == QStringLiteral("r--"));
	// A host's codec names the files it takes by their path.
	files.setCodecLookup([](const QString& path) {
		return path.endsWith(QStringLiteral("large.bin")) ? QStringLiteral("Waveform")
		     : path.endsWith(QStringLiteral(".csv"))      ? QStringLiteral("JSON")
		                                                   : QString{};
	});
	CHECK(kindOf(large) == QStringLiteral("codec") && wordsOf(large) == QStringLiteral("Waveform"));
	CHECK(kindOf(events) == QStringLiteral("json") && kindOf(descriptorFile) == QStringLiteral("descriptor"));
	files.setCodecLookup({});
	CHECK(kindOf(large) == QStringLiteral("binary"));
	(void)session;
}

// A different, valid model can expose exactly the same integer ID. A file
// index belongs to its model as well as to one incarnation of its tree.
class ForeignFileIndexes final : public QAbstractItemModel {
public:
	QModelIndex withId(quintptr id, int column = 0) const { return createIndex(0, column, id); }
	QModelIndex index(int, int, const QModelIndex& = {}) const override { return {}; }
	QModelIndex parent(const QModelIndex&) const override { return {}; }
	int rowCount(const QModelIndex& = {}) const override { return 1; }
	int columnCount(const QModelIndex& = {}) const override { return 2; }
	QVariant data(const QModelIndex&, int = Qt::DisplayRole) const override { return {}; }
};

void fileIndexLifetime()
{
	Peer peer{withDescriptor.view()};
	qt::ConnectionSession session;
	DeviceFilesModel files(&session);
	const auto connect = [&] {
		CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
		CHECK(await([&] { return session.ready() && files.available() && !files.loading() && files.fileCount() == 4; }));
	};
	const auto rejected = [&](const QModelIndex& index) {
		// This is intentionally a plain index retained by a reactive QML binding:
		// isValid() can remain true after reset, but its old row must be harmless.
		CHECK(index.isValid());
		CHECK(!files.data(index, Qt::DisplayRole).isValid());
		for (int role = DeviceFilesModel::NameRole; role <= DeviceFilesModel::AccessWordsRole; ++role)
			CHECK(!files.data(index, role).isValid());
		CHECK(files.fileAt(index).isEmpty());
		CHECK(files.pathAt(index).isEmpty());
		CHECK(!files.isFile(index) && !files.isSelected(index));
		CHECK(!files.parent(index).isValid());
		CHECK(files.rowCount(index) == 0 && !files.index(0, 0, index).isValid());
		CHECK(files.filesUnder(index).isEmpty());
		CHECK(files.selectedFiles(index).isEmpty() && files.selection(index).isEmpty());
		CHECK(files.flags(index) == Qt::NoItemFlags);
	};
	connect();
	const auto firstFile = files.indexOfPath(QStringLiteral("/logs/events.csv"));
	const auto firstFolder = files.indexOfPath(QStringLiteral("/logs"));
	QPersistentModelIndex persistent = firstFile;
	CHECK(firstFile.isValid() && firstFolder.isValid() && persistent.isValid());
	session.disconnect();
	CHECK(!files.available() && files.fileCount() == 0 && !persistent.isValid());
	rejected(firstFile);
	rejected(firstFolder);
	CHECK(files.selectedFiles(firstFile).isEmpty() && files.selection(firstFile).isEmpty());
	CHECK(files.filesUnder().isEmpty());
	connect();
	std::vector<QModelIndex> old{firstFile, firstFolder};
	for (int pass = 0; pass < 3; ++pass) {
		const auto currentFile = files.indexOfPath(QStringLiteral("/logs/events.csv"));
		const auto currentFolder = files.indexOfPath(QStringLiteral("/logs"));
		CHECK(currentFile.isValid() && currentFolder.isValid() && files.isFile(currentFile));
		for (const auto& previous : old) {
			rejected(previous);
			CHECK(previous.internalId() != currentFile.internalId() && previous.internalId() != currentFolder.internalId());
		}
		// No selection exists: even the wrappers must not revive an old file.
		CHECK(files.selectedFiles(old.front()).isEmpty() && files.selection(old.front()).isEmpty());
		CHECK(files.filesUnder().size() == 4 && files.rowCount() == 3);
		ForeignFileIndexes foreign;
		for (int column = 0; column < 2; ++column) {
			const auto other = foreign.withId(currentFile.internalId(), column);
			CHECK(other.model() != &files && other.internalId() == currentFile.internalId());
			rejected(other);
		}
		CHECK(!files.index(0, 1).isValid() && !files.index(0, 1, currentFolder).isValid());
		// A rejected stale or foreign selection request is not "select none".
		files.selectOnly(currentFile);
		CHECK(files.selectedPaths() == QStringList{QStringLiteral("/logs/events.csv")});
		unsigned changed = 0;
		const auto observer = QObject::connect(&files, &DeviceFilesModel::selectionChanged, [&] { ++changed; });
		for (const auto& previous : old) {
			files.select(previous, false);
			files.toggleSelected(previous);
			files.selectOnly(previous);
			files.selectIndexes({QVariant::fromValue(previous)}, false);
		}
		const auto other = foreign.withId(currentFile.internalId());
		files.select(other, false);
		files.toggleSelected(other);
		files.selectOnly(other);
		files.selectIndexes({QVariant::fromValue(other)}, false);
		CHECK(changed == 0 && files.selectedPaths() == QStringList{QStringLiteral("/logs/events.csv")});
		QObject::disconnect(observer);
		files.clearSelection();
		old.push_back(currentFile);
		old.push_back(currentFolder);
		persistent = currentFile;
		files.refresh();
		CHECK(await([&] { return !files.loading() && files.fileCount() == 4; }));
		CHECK(!persistent.isValid());
	}
	for (const auto& previous : old)
		rejected(previous);
	session.disconnect();

	// A direct receiver may retire the session while a Stat result is being
	// published. Continuing to its parent or to the next Stat would use old nodes.
	{
		Peer statPeer{withDescriptor.view()};
		qt::ConnectionSession statSession;
		DeviceFilesModel statFiles(&statSession);
		unsigned published = 0;
		QObject::connect(&statFiles, &QAbstractItemModel::dataChanged, &statSession,
		                 [&](const QModelIndex&, const QModelIndex&) {
			                 ++published;
			                 statSession.disconnect();
		                 });
		CHECK(statSession.connectTcpReference(QStringLiteral("127.0.0.1"), statPeer.listener.serverPort()));
		CHECK(await([&] { return published != 0 && !statFiles.available() && !statFiles.loading(); }));
		CHECK(published == 1 && statFiles.fileCount() == 0 && !statSession.ready() && !statSession.busy());
	}
	// A multi-row selection has a set of old nodes awaiting publication. Stop
	// immediately if its first dataChanged receiver resets the source tree.
	{
		Peer selectionPeer{withDescriptor.view()};
		qt::ConnectionSession selectionSession;
		DeviceFilesModel selectionFiles(&selectionSession);
		CHECK(selectionSession.connectTcpReference(QStringLiteral("127.0.0.1"), selectionPeer.listener.serverPort()));
		CHECK(await([&] { return selectionFiles.available() && !selectionFiles.loading() && selectionFiles.fileCount() == 4; }));
		unsigned published = 0, summaries = 0;
		QObject::connect(&selectionFiles, &DeviceFilesModel::selectionChanged, &selectionSession, [&] { ++summaries; });
		QObject::connect(&selectionFiles, &QAbstractItemModel::dataChanged, &selectionSession,
		                 [&](const QModelIndex&, const QModelIndex&) {
			                 ++published;
			                 selectionSession.disconnect();
		                 });
		selectionFiles.select(selectionFiles.indexOfPath(QStringLiteral("/logs")), true);
		CHECK(published == 1 && summaries == 1 && !selectionFiles.available() && selectionFiles.fileCount() == 0);
		CHECK(selectionFiles.selectedCount() == 0 && !selectionSession.ready() && !selectionSession.busy());
	}
	// Reclassifying the rows publishes them too; its first receiver may reset
	// all the remaining nodes before their new icons are announced.
	{
		Peer codecPeer{withDescriptor.view()};
		qt::ConnectionSession codecSession;
		DeviceFilesModel codecFiles(&codecSession);
		CHECK(codecSession.connectTcpReference(QStringLiteral("127.0.0.1"), codecPeer.listener.serverPort()));
		CHECK(await([&] { return codecFiles.available() && !codecFiles.loading() && codecFiles.fileCount() == 4; }));
		unsigned published = 0;
		QObject::connect(&codecFiles, &QAbstractItemModel::dataChanged, &codecSession,
		                 [&](const QModelIndex&, const QModelIndex&) {
			                 ++published;
			                 codecSession.disconnect();
		                 });
		codecFiles.setCodecLookup([](const QString&) { return QStringLiteral("Custom"); });
		CHECK(published == 1 && !codecFiles.available() && codecFiles.fileCount() == 0 && !codecSession.busy());
	}
	// A host codec is user code. It can retire this source while the lookup is
	// running: no kind may then be cached into, or returned from, its freed node.
	{
		Peer lookupPeer{withDescriptor.view()};
		qt::ConnectionSession lookupSession;
		DeviceFilesModel lookupFiles(&lookupSession);
		CHECK(lookupSession.connectTcpReference(QStringLiteral("127.0.0.1"), lookupPeer.listener.serverPort()));
		CHECK(await([&] { return lookupFiles.available() && !lookupFiles.loading() && lookupFiles.fileCount() == 4; }));
		unsigned calls = 0;
		QString requested;
		lookupFiles.setCodecLookup([&](const QString& path) {
			++calls;
			requested = path;
			lookupSession.disconnect();
			return QStringLiteral("Custom");
		});
		const auto index = lookupFiles.indexOfPath(QStringLiteral("/logs/events.csv"));
		CHECK(index.isValid() && !lookupFiles.data(index, DeviceFilesModel::KindRole).isValid());
		CHECK(calls == 1 && requested == QStringLiteral("/logs/events.csv") && !lookupFiles.available() &&
		      lookupFiles.fileCount() == 0 && !lookupSession.busy());
	}
}

void downloads(qt::ConnectionSession& session, DeviceFilesModel& files, const QString& folder)
{
	DeviceFileTransfers transfers(&session);
	const auto events = files.indexOfPath(QStringLiteral("/logs/events.csv"));
	const auto large = files.indexOfPath(QStringLiteral("/logs/large.bin"));
	const auto eventsLocal = DeviceFileTransfers::localPathFor(folder, QStringLiteral("/logs/events.csv"));
	CHECK(eventsLocal.endsWith(QStringLiteral("logs/events.csv")));
	const auto row = transfers.download(QStringLiteral("/logs/events.csv"),
	                                    files.data(events, DeviceFilesModel::FileIndexRole).toInt(),
	                                    eventsBytes.size(), eventsLocal);
	CHECK(row == 0 && transfers.activeCount() >= 1);
	CHECK(ended(transfers, row) == DeviceFileTransfers::State::Saved);
	CHECK(sameBytes(eventsLocal, eventsBytes));
	CHECK(transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString() == QStringLiteral("Saved"));

	// A large file, its progress seen while it is read, then whole on disk.
	const auto largeLocal = DeviceFileTransfers::localPathFor(folder, QStringLiteral("/logs/large.bin"));
	const auto largeIndex = files.data(large, DeviceFilesModel::FileIndexRole).toInt();
	const auto whole = transfers.download(QStringLiteral("/logs/large.bin"), largeIndex, largeBytes.size(), largeLocal);
	bool sawProgress = false, sawSummary = false;
	CHECK(await([&] {
		const auto progress = transfers.data(transfers.index(whole), DeviceFileTransfers::ProgressRole).toDouble();
		sawProgress = sawProgress || (progress > 0 && progress < 1);
		sawSummary = sawSummary || transfers.summary().startsWith(QStringLiteral("Downloading large.bin"));
		return !transfers.data(transfers.index(whole), DeviceFileTransfers::ActiveRole).toBool();
	}));
	CHECK(sawProgress && sawSummary);
	CHECK(ended(transfers, whole) == DeviceFileTransfers::State::Saved && sameBytes(largeLocal, largeBytes));
	CHECK(transfers.activeCount() == 0 && transfers.summary().isEmpty());

	// Cancelled midway: no file under the real name.
	const auto cancelledLocal = folder + QStringLiteral("/cancelled.bin");
	const auto stopped = transfers.download(QStringLiteral("/logs/large.bin"), largeIndex, largeBytes.size(), cancelledLocal);
	CHECK(await([&] {
		return transfers.data(transfers.index(stopped), DeviceFileTransfers::ReceivedRole).toULongLong() > 20000;
	}));
	transfers.cancel(stopped);
	CHECK(ended(transfers, stopped) == DeviceFileTransfers::State::Cancelled);
	CHECK(!QFile::exists(cancelledLocal));
	transfers.clearFinished();
	CHECK(transfers.rowCount() == 0);
}

// Between the asking for a download and its last byte somebody may write to the very place: a file
// that waits its turn, a slow line. What was not there or was another then is kept.
void whatCameMeanwhile(qt::ConnectionSession& session, DeviceFilesModel& files, const QString& folder)
{
	using State = DeviceFileTransfers::State;
	const auto indexOf = [&](const char* path) {
		return files.data(files.indexOfPath(QString::fromLatin1(path)), DeviceFilesModel::FileIndexRole).toInt();
	};
	const auto put = [](const QString& path, const QByteArray& bytes) {
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
	};
	const auto bytesOf = [](const QString& path) {
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
	};
	DeviceFileTransfers transfers(&session);
	const auto place = folder + QStringLiteral("/meanwhile");
	const auto large = [&](const QString& to) {
		return transfers.download(QStringLiteral("/logs/large.bin"), indexOf("/logs/large.bin"), largeBytes.size(), to);
	};
	const auto events = [&](const QString& to) {
		return transfers.download(QStringLiteral("/logs/events.csv"), indexOf("/logs/events.csv"), eventsBytes.size(), to);
	};
	const auto said = [&](int row) { return transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString(); };
	const auto came = place + QStringLiteral("/came.csv"), changed = place + QStringLiteral("/changed.csv"),
	           same = place + QStringLiteral("/same.csv"), gone = place + QStringLiteral("/gone.csv"),
	           running = place + QStringLiteral("/running.bin");
	put(changed, "before");
	put(same, "before");
	put(gone, "before");
	const int first = large(running), second = events(came), third = events(changed), fourth = events(same), fifth = events(gone);
	CHECK(first == 0 && fifth == 4 && transfers.activeCount() == 5);
	put(running, "written while it was read");
	put(came, "a person's");
	put(changed, "a person's, longer");
	CHECK(QFile::remove(gone));
	CHECK(ended(transfers, first) == State::Failed && bytesOf(running) == "written while it was read");
	CHECK(ended(transfers, second) == State::Failed && bytesOf(came) == "a person's");
	CHECK(ended(transfers, third) == State::Failed && bytesOf(changed) == "a person's, longer");
	CHECK(said(second) == QStringLiteral("Not saved: a file came there meanwhile and was kept. Try again replaces it."));
	CHECK(said(third) == QStringLiteral("Not saved: the file there was changed meanwhile and was kept. Try again replaces it."));
	// What was seen when it was asked for is replaced, and what is gone is no reason.
	CHECK(ended(transfers, fourth) == State::Saved && sameBytes(same, eventsBytes));
	CHECK(ended(transfers, fifth) == State::Saved && sameBytes(gone, eventsBytes));
	// The row says what Retry does, so it does it - with what is there now, and with nothing later.
	CHECK(transfers.retry(third) && ended(transfers, third) == State::Saved && sameBytes(changed, eventsBytes));
	CHECK(transfers.retry(first) && transfers.retry(second));
	put(came, "a person's again");
	CHECK(ended(transfers, second) == State::Failed && bytesOf(came) == "a person's again");
	CHECK(ended(transfers, first) == State::Saved && sameBytes(running, largeBytes));
	// Retry of one that failed for another reason keeps to what was there when it was asked for.
	const auto cancelled = place + QStringLiteral("/cancelled.csv");
	const int sixth = large(running), seventh = events(cancelled);
	transfers.cancel(seventh);
	put(cancelled, "a person's");
	CHECK(transfers.retry(seventh));
	CHECK(ended(transfers, seventh) == State::Failed && bytesOf(cancelled) == "a person's");
	// Two of the same place: the first is no stranger to the second.
	CHECK(ended(transfers, sixth) == State::Saved);
	const int eighth = large(running), ninth = large(running);
	CHECK(ended(transfers, eighth) == State::Saved && ended(transfers, ninth) == State::Saved);
	// Read to be shown: the copy that was saved meanwhile stays, and the tab says why.
	telemetry::ux::OpenFiles open;
	const auto copy = place + QStringLiteral("/copy.csv");
	put(copy, "before");
	CHECK(large(running) >= 0);
	CHECK(transfers.openIn(&open, QStringLiteral("/logs/events.csv"), indexOf("/logs/events.csv"), eventsBytes.size(), copy) >= 0);
	put(copy, "edited and saved");
	auto* shown = open.contentFor(copy);
	CHECK(shown && await([&] { return !shown->loading() && transfers.activeCount() == 0; }));
	CHECK(bytesOf(copy) == "edited and saved" &&
	      shown->problem() == QStringLiteral("events.csv was not read: The copy here was changed meanwhile and was kept. Reading it again replaces it."));
}

// Host paths and operation identity stay unambiguous; publication callbacks
// may clear rows or destroy the transfer model without retaining a Job&.
void transferSafety(qt::ConnectionSession& session, DeviceFilesModel& files, const QString& folder)
{
	using State = DeviceFileTransfers::State;
	const auto path = QStringLiteral("/logs/events.csv");
	const auto source = files.data(files.indexOfPath(path), DeviceFilesModel::FileIndexRole).toInt();
	// Failure before the first READ still has exactly one completion, with its
	// row and local path available to the Problems adapter.
	const auto blocker = folder + QStringLiteral("/prestart-blocker");
	{ QFile file(blocker); CHECK(file.open(QIODevice::WriteOnly)); }
	{
		DeviceFileTransfers transfers(&session);
		int completed = 0;
		QObject::connect(&transfers, &DeviceFileTransfers::finished, &transfers,
		                 [&](int row, State state, const QString& result) {
			                 ++completed;
			                 CHECK(row == 0 && state == State::Failed && result.startsWith(QStringLiteral("Could not write")));
			                 CHECK(transfers.localFileAt(row) == blocker + QStringLiteral("/events.csv"));
		                 });
		CHECK(transfers.download(path, source, eventsBytes.size(), blocker + QStringLiteral("/events.csv")) == 0);
		QCoreApplication::processEvents();
		CHECK(completed == 1 && transfers.stateAt(0) == static_cast<int>(State::Failed));
	}
	// clearFinished and forget from either model notification wait through finished;
	// the completion still sees its row once and the clear eventually occurs.
	for (const int how : {0, 1, 2, 3}) {
		const bool throughData = how % 2 == 1, one = how > 1;
		DeviceFileTransfers transfers(&session);
		const auto local = folder + QStringLiteral("/clear-%1.csv").arg(how);
		bool cleared = false;
		int completed = 0;
		const auto clear = [&] {
			if (transfers.rowCount() > 0 && transfers.stateAt(0) == static_cast<int>(State::Saved)) {
				cleared = true;
				if (one)
					transfers.forget({transfers.idAt(0)});
				else
					transfers.clearFinished();
			}
		};
		if (throughData)
			QObject::connect(&transfers, &QAbstractItemModel::dataChanged, &transfers, clear);
		else
			QObject::connect(&transfers, &DeviceFileTransfers::summaryChanged, &transfers, clear);
		QObject::connect(&transfers, &DeviceFileTransfers::finished, &transfers,
		                 [&](int row, State state, const QString&) {
			                 ++completed;
			                 CHECK(state == State::Saved && transfers.localFileAt(row) == local);
		                 });
		CHECK(transfers.download(path, source, eventsBytes.size(), local) == 0);
		CHECK(await([&] { return cleared && completed == 1 && transfers.rowCount() == 0; }));
		CHECK(sameBytes(local, eventsBytes));
	}
	// Deleting the model itself from the terminal publication is legal too.
	for (const bool throughData : {false, true}) {
		auto* transfers = new DeviceFileTransfers(&session);
		QPointer<DeviceFileTransfers> alive(transfers);
		const auto local = folder + (throughData ? QStringLiteral("/delete-data.csv") : QStringLiteral("/delete-summary.csv"));
		const auto remove = [transfers] {
			if (transfers->rowCount() > 0 && transfers->stateAt(0) == static_cast<int>(State::Saved))
				delete transfers;
		};
		if (throughData)
			QObject::connect(transfers, &QAbstractItemModel::dataChanged, transfers, remove);
		else
			QObject::connect(transfers, &DeviceFileTransfers::summaryChanged, transfers, remove);
		CHECK(transfers->download(path, source, eventsBytes.size(), local) == 0);
		CHECK(await([&] { return alive.isNull(); }) && sameBytes(local, eventsBytes));
	}

	// IDs are exact strings, survive row removal, distinguish two jobs for
	// one local path and are never reused after clearFinished.
	{
		DeviceFileTransfers transfers(&session);
		CHECK(transfers.download(path, source, eventsBytes.size(), blocker + QStringLiteral("/id.csv")) == 0);
		const auto oldId = transfers.idAt(0);
		const auto largeIndex = files.data(files.indexOfPath(QStringLiteral("/logs/large.bin")), DeviceFilesModel::FileIndexRole).toInt();
		const auto local = folder + QStringLiteral("/stable-id.bin");
		CHECK(transfers.download(QStringLiteral("/logs/large.bin"), largeIndex, largeBytes.size(), local) == 1);
		const auto currentId = transfers.idAt(1);
		CHECK(!oldId.isEmpty() && currentId != oldId && transfers.rowOfId(currentId) == 1 &&
		      transfers.data(transfers.index(1), DeviceFileTransfers::IdRole).toString() == currentId);
		transfers.clearFinished();
		CHECK(transfers.rowCount() == 1 && transfers.rowOfId(oldId) == -1 && transfers.rowOfId(currentId) == 0);
		transfers.cancel(0);
		CHECK(ended(transfers, 0) == State::Cancelled);
		transfers.clearFinished();
		CHECK(transfers.download(path, source, eventsBytes.size(), local) == 0 && transfers.idAt(0) != currentId);
		CHECK(ended(transfers, 0) == State::Saved && transfers.rowOfId(QStringLiteral("01")) == -1 &&
		      transfers.rowOfId(QStringLiteral("not-an-id")) == -1 && transfers.idAt(-1).isEmpty());
	}
	// Inserting/removing a row can also destroy the model. No work resumes
	// after those public notifications.
	{
		auto* transfers = new DeviceFileTransfers(&session);
		QPointer<DeviceFileTransfers> alive(transfers);
		QObject::connect(transfers, &QAbstractItemModel::rowsInserted, transfers, [transfers] { delete transfers; });
		CHECK(transfers->download(path, source, eventsBytes.size(), folder + QStringLiteral("/gone-insert.csv")) == -1);
		CHECK(!alive && !QFile::exists(folder + QStringLiteral("/gone-insert.csv")));
	}
	{
		auto* transfers = new DeviceFileTransfers(&session);
		QPointer<DeviceFileTransfers> alive(transfers);
		CHECK(transfers->download(path, source, eventsBytes.size(), folder + QStringLiteral("/gone-remove.csv")) == 0);
		CHECK(ended(*transfers, 0) == State::Saved);
		QObject::connect(transfers, &QAbstractItemModel::rowsRemoved, transfers, [transfers] { delete transfers; });
		transfers->clearFinished();
		CHECK(!alive);
	}

	// Cancellation of a waiting row may synchronously deliver finished and
	// destroy the model while cancelAll/cancelFor still have rows to visit.
	for (const bool all : {false, true}) {
		auto* transfers = new DeviceFileTransfers(&session);
		QPointer<DeviceFileTransfers> alive(transfers);
		const auto largeIndex = files.data(files.indexOfPath(QStringLiteral("/logs/large.bin")), DeviceFilesModel::FileIndexRole).toInt();
		CHECK(transfers->download(QStringLiteral("/logs/large.bin"), largeIndex, largeBytes.size(), folder + QStringLiteral("/cancel-active.bin")) == 0);
		const auto waiting = folder + QStringLiteral("/cancel-waiting.csv");
		CHECK(transfers->download(path, source, eventsBytes.size(), waiting) == 1);
		QObject::connect(transfers, &DeviceFileTransfers::finished, transfers,
		                 [transfers](int, State, const QString&) { delete transfers; });
		if (all)
			transfers->cancelAll();
		else
			transfers->cancelFor(waiting);
		CHECK(!alive && await([&] { return !session.busy(); }));
	}

	// Resource accepts all these distinct names; the host's path mapping
	// would alias them. Either download fails explicitly before a local file
	// is opened, rather than letting the later one overwrite the first.
	const auto aliases = resource::filesystem(
	    resource::file("/telemetry/descriptor.bin", descriptorFile),
	    resource::file("/logs/a:b", eventsFile), resource::file("/logs/a?b", settingsFile),
	    resource::file("/logs/Case.bin", eventsFile), resource::file("/logs/case.bin", settingsFile));
	Peer aliased{aliases.view()};
	qt::ConnectionSession other;
	CHECK(other.connectTcpReference(QStringLiteral("127.0.0.1"), aliased.listener.serverPort()));
	CHECK(await([&] { return other.ready(); }));
	DeviceFileTransfers ambiguous(&other);
	int rejected = 0;
	QObject::connect(&ambiguous, &DeviceFileTransfers::finished, &ambiguous,
	                 [&](int, State state, const QString& result) {
		                 ++rejected;
		                 CHECK(state == State::Failed && result.contains(QStringLiteral("same local name")));
	                 });
	for (int index = 1; index < other.discoveredPaths().size(); ++index) {
		const auto devicePath = other.discoveredPaths()[index];
		const auto local = DeviceFileTransfers::localPathFor(folder + QStringLiteral("/aliases"), devicePath);
		CHECK(ambiguous.download(devicePath, index, 0, local) >= 0);
		CHECK(!QFile::exists(local));
	}
	CHECK(rejected == 4 && ambiguous.activeCount() == 0);
	other.disconnect();

	// A cancelled download cannot reuse its old numeric index after a new
	// discovery, even if another file happens to occupy it now.
	const auto reordered = resource::filesystem(
	    resource::file("/telemetry/descriptor.bin", descriptorFile),
	    resource::file("/cfg/settings.csv", settingsFile), resource::file("/logs/events.csv", eventsFile));
	Peer old{withDescriptor.view()}, next{reordered.view()};
	qt::ConnectionSession changing;
	CHECK(changing.connectTcpReference(QStringLiteral("127.0.0.1"), old.listener.serverPort()));
	CHECK(await([&] { return changing.ready(); }));
	DeviceFileTransfers previous(&changing);
	const auto cancelledLocal = folder + QStringLiteral("/old-list.csv");
	CHECK(previous.download(path, 1, eventsBytes.size(), cancelledLocal) == 0);
	previous.cancel(0);
	CHECK(ended(previous, 0) == State::Cancelled);
	changing.disconnect();
	CHECK(await([&] { return !changing.filesSupported(); }));
	CHECK(changing.connectTcpReference(QStringLiteral("127.0.0.1"), next.listener.serverPort()));
	CHECK(await([&] { return changing.ready(); }));
	CHECK(changing.discoveredPaths()[1] != path && !previous.retry(0));
	CHECK(previous.data(previous.index(0), DeviceFileTransfers::ResultRole).toString().contains(QStringLiteral("the connection is another one now")) &&
	      !QFile::exists(cancelledLocal));
	// A fresh request must also use the current index for its advertised path.
	DeviceFileTransfers wrongIndex(&changing);
	CHECK(wrongIndex.download(path, 1, eventsBytes.size(), folder + QStringLiteral("/wrong-index.csv")) == 0);
	CHECK(ended(wrongIndex, 0) == State::Failed && !QFile::exists(folder + QStringLiteral("/wrong-index.csv")));
	changing.disconnect();
}

// Uploads: a saved copy written back to the device's file, checked against
// its record first, written, saved when the device keeps files, read back;
// the bytes read back become the record and the viewer's reference. Every
// ending has its outcome; a row can be tried again, or written anyway.
void uploads(const QString& folder)
{
	using telemetry::ux::DeviceBytes;
	using State = DeviceFileTransfers::State;
	using Outcome = DeviceFileTransfers::Outcome;
	Peer peer{writable.view()};
	qt::ConnectionSession session;
	DeviceFilesModel files(&session);
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
	CHECK(await([&] {
		return files.available() && !files.loading() && files.fileCount() == 5;
	}));
	DeviceFileTransfers transfers(&session);
	transfers.setKeepDeviceBytes(true);
	const auto device = folder + QStringLiteral("/uploads/Writable [9]");
	const auto indexOf = [&](const char* path) {
		return files.data(files.indexOfPath(QString::fromLatin1(path)), DeviceFilesModel::FileIndexRole).toInt();
	};
	const auto copyOf = [&](const char* path) {
		return DeviceFileTransfers::localPathFor(device, QString::fromLatin1(path));
	};
	const auto put = [](const QString& path, const QByteArray& bytes) {
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
	};
	const auto bytesOf = [](const auto& array) {
		return QByteArray(reinterpret_cast<const char*>(array.data()), static_cast<qsizetype>(array.size()));
	};
	// A copy as read, with its record; then edited and saved.
	const auto readAndEdit = [&](const char* path, const QByteArray& deviceBytes, const QByteArray& edited) {
		const auto local = copyOf(path);
		CHECK(put(local, deviceBytes) &&
		      DeviceBytes::keep(device, local, QString::fromLatin1(path), QDateTime::currentDateTime()).isEmpty() &&
		      put(local, edited));
		return local;
	};
	const auto upload = [&](const char* path, const QString& local, bool overwrite = false, QObject* viewer = nullptr) {
		const auto row = transfers.upload(QString::fromLatin1(path), indexOf(path), local, device, overwrite, viewer);
		CHECK(row >= 0 && transfers.data(transfers.index(row), DeviceFileTransfers::UploadRole).toBool());
		return row;
	};
	const auto result = [&](int row) {
		return transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString();
	};
	const auto outcome = [&](int row) {
		return static_cast<Outcome>(transfers.data(transfers.index(row), DeviceFileTransfers::OutcomeRole).toInt());
	};
	const auto retried = [&](int row, bool overwrite) {
		CHECK(transfers.retry(row, overwrite));
		return ended(transfers, row);
	};
	keptStore.bytes.fill(std::byte{'a'});
	const auto edited = QByteArray(16, 'b');

	// Written, saved, read back: the record is the new bytes, as written, and
	// the viewer's copy now the same as the device's. The steps are seen.
	auto local = readAndEdit("/cfg/kept.bin", QByteArray(16, 'a'), edited);
	telemetry::ux::OpenFiles viewer;
	const auto lookup = DeviceBytes::lookup();
	viewer.setReferenceLookup(lookup);
	viewer.open(local, QStringLiteral("/cfg/kept.bin"));
	auto* content = viewer.contentFor(local);
	CHECK(content && content->hasReference() && content->referenceDiffers() == 16);
	auto row = upload("/cfg/kept.bin", local, false, &viewer);
	bool sawWriting = false;
	CHECK(await([&] {
		sawWriting = sawWriting || transfers.summary().startsWith(QStringLiteral("Writing kept.bin"));
		return !transfers.data(transfers.index(row), DeviceFileTransfers::ActiveRole).toBool();
	}));
	CHECK(ended(transfers, row) == State::Written && outcome(row) == Outcome::Checked &&
	      result(row) == QStringLiteral("Written · checked") && sawWriting);
	CHECK(bytesOf(keptStore.bytes) == edited && keptStore.applied == 1 && keptStore.saves == 1 &&
	      DeviceBytes::matches(local, QStringLiteral("/cfg/kept.bin"), edited) && DeviceBytes::find(local)->written &&
	      content->hasReference() && content->referenceDiffers() == 0 &&
	      content->referenceLabel().contains(QStringLiteral("as written")));

	// The device changed since it was read, or is another one, for this one does
	// not say which it is: nothing written; written anyway when the row is tried
	// again with overwrite.
	keptStore.bytes.fill(std::byte{'c'});
	CHECK(put(local, QByteArray(16, 'd')));
	row = upload("/cfg/kept.bin", local);
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::Changed &&
	      result(row).startsWith(QStringLiteral("Not written: the device's file is not the one that was read at ")) &&
	      result(row).endsWith(QStringLiteral(": changed there, or another device")) &&
	      keptStore.bytes[0] == std::byte{'c'} && keptStore.applied == 1);
	CHECK(retried(row, true) == State::Written && outcome(row) == Outcome::Checked &&
	      keptStore.bytes[0] == std::byte{'d'} && keptStore.saves == 2);
	CHECK(!transfers.retry(row, true));

	// No record of the device's file, or one of another path: not known here.
	const auto stray = copyOf("/cfg/stray.bin");
	CHECK(put(stray, QByteArray(16, 'e')));
	row = transfers.upload(QStringLiteral("/cfg/kept.bin"), indexOf("/cfg/kept.bin"), stray, device);
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::NotKnown &&
	      result(row).contains(QStringLiteral("what the device had is not known")) && keptStore.bytes[0] == std::byte{'d'});
	CHECK(put(stray, QByteArray(16, 'd')) &&
	      DeviceBytes::keep(device, stray, QStringLiteral("/cfg/unkept.bin"), QDateTime::currentDateTime()).isEmpty());
	row = transfers.upload(QStringLiteral("/cfg/kept.bin"), indexOf("/cfg/kept.bin"), stray, device);
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::NotKnown);
	// A copy outside the device's folder, or no folder: not queued.
	CHECK(transfers.upload(QStringLiteral("/cfg/kept.bin"), indexOf("/cfg/kept.bin"),
	                       folder + QStringLiteral("/outside.bin"), device) == -1 &&
	      transfers.upload(QStringLiteral("/cfg/kept.bin"), indexOf("/cfg/kept.bin"), stray) == -1);
	// The protocol's own files, whatever their Stat says: not queued.
	CHECK(transfers.upload(QStringLiteral("/telemetry/identity.bin"), indexOf("/cfg/kept.bin"), stray, device,
	                       true) == -1 &&
	      transfers.upload(QStringLiteral("/telemetry/session.bin"), indexOf("/cfg/kept.bin"), stray, device) == -1);
	// An index that no longer names the path: refused before anything is read.
	row = transfers.upload(QStringLiteral("/cfg/kept.bin"), indexOf("/cfg/unkept.bin"), copyOf("/cfg/kept.bin"),
	                       device, true);
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::Failed &&
	      result(row).contains(QStringLiteral("list of files")));

	// A device without save(): kept until it restarts.
	unkeptStore.bytes.fill(std::byte{'u'});
	local = readAndEdit("/cfg/unkept.bin", QByteArray(16, 'u'), QByteArray(16, 'v'));
	row = upload("/cfg/unkept.bin", local);
	CHECK(ended(transfers, row) == State::Written && outcome(row) == Outcome::Checked &&
	      result(row) == QStringLiteral("Written · checked · kept until the device restarts") &&
	      unkeptStore.bytes[0] == std::byte{'v'});

	// The device keeps a byte its own way: written, said so, and the record
	// is what it holds, not the copy.
	keptStore.ownFirstByte = true;
	CHECK(put(copyOf("/cfg/kept.bin"), QByteArray(16, 'f')));
	row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"));
	CHECK(ended(transfers, row) == State::Written && outcome(row) == Outcome::ReadBackDiffers &&
	      result(row) == QStringLiteral("Written · 1 byte reads back different"));
	auto held = QByteArray(16, 'f');
	held[0] = '#';
	CHECK(DeviceBytes::matches(copyOf("/cfg/kept.bin"), QStringLiteral("/cfg/kept.bin"), held));
	keptStore.ownFirstByte = false;

	// The device refuses the content: nothing written, the record kept.
	keptStore.guarded = true;
	auto refused = held;
	refused[0] = '\xff';
	CHECK(put(copyOf("/cfg/kept.bin"), refused));
	row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"));
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::NotWritable &&
	      result(row) == QStringLiteral("Not written: the device refused the content") &&
	      DeviceBytes::matches(copyOf("/cfg/kept.bin"), QStringLiteral("/cfg/kept.bin"), held));
	keptStore.guarded = false;

	// It has no room for it, which a person can do something about; or not now, and then the same press is good a moment later. A number of a device made later is said as it is.
	CHECK(put(copyOf("/cfg/kept.bin"), QByteArray(16, 'r')));
	for (const auto& [number, words] : {std::pair(resource::Status::NoRoom, QStringLiteral("there is no room on the device for a file of 16\u00a0B")),
	                                    std::pair(resource::Status::Busy, QStringLiteral("the device cannot do it just now, try again in a moment"))}) {
		keptStore.refusal = number;
		row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"));
		CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::NotWritable && result(row) == QStringLiteral("Not written: ") + words &&
		      DeviceBytes::matches(copyOf("/cfg/kept.bin"), QStringLiteral("/cfg/kept.bin"), held));
	}
	keptStore.refusal = resource::Status::Ok;
	CHECK(retried(row, false) == State::Written && outcome(row) == Outcome::Checked && keptStore.bytes[0] == std::byte{'r'});
	// A number of a device made later: nobody here knows what it did with the piece.
	const auto unnamed = QStringLiteral("the device reported an error this program does not know (number 12)");
	CHECK(put(copyOf("/cfg/kept.bin"), QByteArray(16, 'R')));
	keptStore.refusal = resource::Status::InternalError;
	peer.number = 12;
	row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"));
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::Partial && result(row).startsWith(QStringLiteral("Writing stopped at 0")) &&
	      result(row).contains(unnamed + QStringLiteral(". The device's kept.bin may now be part old, part new.")));
	keptStore.refusal = resource::Status::Ok;
	peer.number = 0;
	// Written, and then it says not now to who reads it back: asked once more, and no oftener.
	for (const int times : {1, 2}) {
		keptStore.onWrite = [times] { keptStore.busy = times; };
		row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"), true);
		CHECK(ended(transfers, row) == State::Written && keptStore.busy == 0 && outcome(row) == (times == 1 ? Outcome::Checked : Outcome::NotChecked) &&
		      result(row) == (times == 1 ? QStringLiteral("Written · checked") : QStringLiteral("Written · not checked: the device cannot do it just now, try again in a moment")));
	}
	// Cancelled while it waits to ask once more: at once, and it does not ask.
	keptStore.onWrite = [] { keptStore.busy = 9; };
	row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"), true);
	CHECK(await([&] { return keptStore.busy == 8; }));
	transfers.cancel(row);
	CHECK(ended(transfers, row) == State::Written && result(row) == QStringLiteral("Written · not checked: cancelled") && keptStore.busy == 8);
	keptStore.onWrite = {};
	keptStore.busy = 0;
	// What the device writes itself just then cannot be read either: said so, and it can be asked again; while it is watched that goes by itself.
	keptStore.busy = 1;
	row = transfers.download(QStringLiteral("/cfg/kept.bin"), indexOf("/cfg/kept.bin"), 16, folder + QStringLiteral("/busy.bin"));
	CHECK(ended(transfers, row) == State::Failed && result(row) == QStringLiteral("the device cannot do it just now, try again in a moment"));
	CHECK(retried(row, false) == State::Saved);
	{
		telemetry::ux::DeviceFileLive live(&session, &files, QStringLiteral("/cfg/kept.bin"));
		live.setInterval(50);
		keptStore.busy = 3;
		live.setRunning(true);
		CHECK(await([&] { return live.problem() == QStringLiteral("the device cannot give the file just now"); }) && live.running() && live.reads() == 0);
		CHECK(await([&] { return live.reads() > 0; }) && live.problem().isEmpty() && live.running() && keptStore.busy == 0);
		live.setRunning(false);
		CHECK(await([&] { return !live.reading(); }));
		// A number that nobody here knows ends it, and it says which.
		keptStore.busySays = resource::Status::InternalError;
		for (const char number : {char(0), char(12)}) {
			keptStore.busy = 1;
			peer.number = number;
			live.setRunning(true);
			CHECK(await([&] { return !live.running(); }) && live.problem() == (number ? unnamed : QStringLiteral("the device refused to read the file")));
		}
		keptStore.busySays = resource::Status::Busy;
		peer.number = 0;
	}

	// Another size, and a file the device does not let be written.
	CHECK(put(copyOf("/cfg/kept.bin"), QByteArray(15, 'g')));
	row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"));
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::SizeDiffers &&
	      result(row).contains(QStringLiteral("cannot change a file's size")));
	local = readAndEdit("/cfg/fixed.bin", bytesOf(fixedBytes), QByteArray(16, 'h'));
	row = upload("/cfg/fixed.bin", local);
	CHECK(ended(transfers, row) == State::Failed && outcome(row) == Outcome::NotWritable &&
	      result(row) == QStringLiteral("Not written: the device does not allow writing it"));

	// Cancelled while checking a small file: nothing written, even when its
	// one READ was already on its way.
	CHECK(put(copyOf("/cfg/kept.bin"), QByteArray(16, 'k')) &&
	      DeviceBytes::keep(device, copyOf("/cfg/kept.bin"), QStringLiteral("/cfg/kept.bin"),
	                        QDateTime::currentDateTime())
	          .isEmpty());
	keptStore.bytes.fill(std::byte{'k'});
	CHECK(put(copyOf("/cfg/kept.bin"), QByteArray(16, 'l')));
	const auto appliedBefore = keptStore.applied;
	row = upload("/cfg/kept.bin", copyOf("/cfg/kept.bin"));
	transfers.cancel(row);
	CHECK(ended(transfers, row) == State::Cancelled && outcome(row) == Outcome::Failed &&
	      result(row) == QStringLiteral("Cancelled · nothing written") && keptStore.applied == appliedBefore);

	// Cancelled while writing: may be part old, part new, the record gone,
	// the step seen; written whole when tried again with overwrite.
	bigStore.bytes.fill(std::byte{'i'});
	local = readAndEdit("/cfg/big.bin", QByteArray(65536, 'i'), QByteArray(65536, 'j'));
	row = upload("/cfg/big.bin", local);
	bool sawChecking = false, sawProgress = false;
	CHECK(await([&] {
		const auto at = transfers.index(row);
		const auto step = static_cast<DeviceFileTransfers::Step>(transfers.data(at, DeviceFileTransfers::StepRole).toInt());
		sawChecking = sawChecking ||
		              transfers.data(at, DeviceFileTransfers::FiguresRole).toString().startsWith(QStringLiteral("checking · "));
		const auto progress = transfers.data(at, DeviceFileTransfers::ProgressRole).toDouble();
		sawProgress = sawProgress || (progress > 0 && progress < 1);
		return step == DeviceFileTransfers::Step::Write &&
		       transfers.data(at, DeviceFileTransfers::ReceivedRole).toULongLong() > 4096;
	}));
	transfers.cancel(row);
	CHECK(ended(transfers, row) == State::Cancelled && outcome(row) == Outcome::Partial &&
	      result(row).startsWith(QStringLiteral("Cancelled at ")) &&
	      result(row).contains(QStringLiteral("big.bin may now be part old, part new")) && !DeviceBytes::find(local) &&
	      sawChecking && sawProgress);
	CHECK(retried(row, true) == State::Written && outcome(row) == Outcome::Checked &&
	      bigStore.bytes[65535] == std::byte{'j'} &&
	      DeviceBytes::matches(local, QStringLiteral("/cfg/big.bin"), QByteArray(65536, 'j')));
	// This device announces nothing: pieces of 1024 bytes.
	CHECK(!session.batchCapability() && bigStore.largest == 1024 && bigStore.pieces == 64);
	CHECK(transfers.activeCount() == 0);

	// The program's lock (allowChanges): what is being written goes on to its end, and nothing else begins.
	const auto locked = QStringLiteral("Not written: changes to the device were locked");
	const auto stepOf = [&](int at) {
		return static_cast<DeviceFileTransfers::Step>(transfers.data(transfers.index(at), DeviceFileTransfers::StepRole).toInt());
	};
	const auto held9 = [&](int at) {
		return ended(transfers, at) == State::Cancelled && outcome(at) == Outcome::Failed && result(at) == locked;
	};
	keptStore.bytes.fill(std::byte{'n'});
	const auto small = readAndEdit("/cfg/kept.bin", QByteArray(16, 'n'), QByteArray(16, 'o'));
	CHECK(put(local, QByteArray(65536, 'p')));
	CHECK(transfers.allowChanges());
	// One that still compares.
	const auto big = upload("/cfg/big.bin", local);
	CHECK(await([&] { return transfers.data(transfers.index(big), DeviceFileTransfers::ReceivedRole).toULongLong() > 0; }) &&
	      stepOf(big) == DeviceFileTransfers::Step::Check);
	transfers.setAllowChanges(false);
	CHECK(held9(big) && bigStore.bytes[0] == std::byte{'j'} && DeviceBytes::matches(local, QStringLiteral("/cfg/big.bin"), QByteArray(65536, 'j')));
	// Asked for while it is locked, and tried again: what the row says stays.
	const auto applied9 = keptStore.applied;
	const auto asked = upload("/cfg/kept.bin", small);
	CHECK(held9(asked) && !transfers.retry(big, true) && result(big) == locked);
	// Reading changes nothing on the device.
	const auto readRow = transfers.download(QStringLiteral("/cfg/kept.bin"), indexOf("/cfg/kept.bin"), 16, folder + QStringLiteral("/locked.bin"));
	CHECK(ended(transfers, readRow) == State::Saved);
	// One that is being written, and one that waits behind it.
	transfers.setAllowChanges(true);
	CHECK(transfers.retry(big));
	const auto behind = upload("/cfg/kept.bin", small);
	CHECK(await([&] {
		return stepOf(big) == DeviceFileTransfers::Step::Write && transfers.data(transfers.index(big), DeviceFileTransfers::ReceivedRole).toULongLong() > 4096;
	}));
	CHECK(transfers.stateAt(behind) == static_cast<int>(State::Waiting));
	transfers.setAllowChanges(false);
	CHECK(transfers.stateAt(behind) == static_cast<int>(State::Cancelled) && held9(behind) && transfers.stateAt(big) == static_cast<int>(State::Writing));
	CHECK(ended(transfers, big) == State::Written && outcome(big) == Outcome::Checked && result(big) == QStringLiteral("Written · checked") &&
	      bigStore.bytes[65535] == std::byte{'p'});
	CHECK(keptStore.applied == applied9 && keptStore.bytes[0] == std::byte{'n'});
	// Allowed again, the same row writes it.
	transfers.setAllowChanges(true);
	CHECK(retried(behind, false) == State::Written && outcome(behind) == Outcome::Checked && keptStore.bytes[0] == std::byte{'o'});
	// A connection that ends says so: neither the lock that comes with it is why, nor a person who has cancelled.
	CHECK(put(local, QByteArray(65536, 'q')) && put(small, QByteArray(16, 'r')));
	const auto cut = upload("/cfg/big.bin", local), after = upload("/cfg/kept.bin", small);
	session.disconnect();
	transfers.setAllowChanges(false);
	CHECK(ended(transfers, cut) == State::Failed && outcome(cut) == Outcome::Failed && result(cut) == QStringLiteral("Not written: the connection was lost") &&
	      ended(transfers, after) == State::Failed && result(after).contains(QStringLiteral("the connection changed")));
	CHECK(transfers.activeCount() == 0 && keptStore.bytes[0] == std::byte{'o'} && bigStore.bytes[0] == std::byte{'p'});
}

// SV-1: a file goes to the device in pieces its receive buffer takes - the
// request it announces in batch.bin, less a file request's own 16 bytes - and
// 1024 at most. The last of them is the buffer exactly: one byte more and the
// device ends the connection.
template<std::size_t Rx>
void filePieces(const QString& folder, std::size_t largest)
{
	using telemetry::ux::DeviceBytes;
	static Store<3000, true> store;
	static tcp::DeviceServer<model, {.rxBytes = Rx, .txBytes = 512, .files = 1}> server{
	    resource::file("/cfg/store.bin", store)};
	CHECK(server.fault() == tcp::DeviceServerFault::None);
	qt::DeviceListener listener{server};
	CHECK(listener.listen());
	qt::ConnectionSession session;
	int left = 0;
	QObject::connect(&listener, &qt::DeviceListener::clientDisconnected, &listener, [&] { ++left; });
	DeviceFilesModel files(&session);
	DeviceFileTransfers transfers(&session);
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), listener.port()));
	CHECK(await([&] {
		return files.available() && !files.loading() && files.indexOfPath(QStringLiteral("/cfg/store.bin")).isValid();
	}));
	const auto path = QStringLiteral("/cfg/store.bin");
	const auto device = folder + QStringLiteral("/pieces/Device %1").arg(Rx);
	const auto local = DeviceFileTransfers::localPathFor(device, path);
	QByteArray bytes(3000, Qt::Uninitialized);
	for (qsizetype at = 0; at < bytes.size(); ++at)
		bytes[at] = static_cast<char>(at % 251);
	CHECK(QDir().mkpath(QFileInfo(local).absolutePath()));
	{
		QFile file(local);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
	}
	const auto row = transfers.upload(path, files.data(files.indexOfPath(path), DeviceFilesModel::FileIndexRole).toInt(),
	                                  local, device, true);
	CHECK(row >= 0);
	const auto state = ended(transfers, row);
	const auto outcome = transfers.data(transfers.index(row), DeviceFileTransfers::OutcomeRole).toInt();
	if (state != DeviceFileTransfers::State::Written || left)
		std::fprintf(stderr, "a device of %zu bytes: %zu pieces, the largest %zu, %d connections ended\n", Rx, store.pieces,
		             store.largest, left);
	CHECK(state == DeviceFileTransfers::State::Written && outcome == static_cast<int>(DeviceFileTransfers::Outcome::Checked) &&
	      !left && listener.connected());
	CHECK(store.applied == 1 && store.largest == largest && store.pieces == (3000 + largest - 1) / largest &&
	      sameBytes(local, store.bytes));
}

// The device's layer: the bytes as read, kept in the device's folder and
// found from the copy alone; a copy compared with them, edits not saved
// included; Restore as one step; a record that does not check is not known.
void deviceLayer(const QString& folder)
{
	using telemetry::ux::DeviceBytes;
	using telemetry::ux::FileContent;
	const auto device = folder + QStringLiteral("/layer/Device [7]");
	const auto local = device + QStringLiteral("/data/x.bin");
	CHECK(QDir().mkpath(device + QStringLiteral("/data")));
	const auto write = [](const QString& path, const QByteArray& bytes) {
		QFile file(path);
		return file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size();
	};
	CHECK(write(local, QByteArray("ABCDEFGH")));
	const auto readAt = QDateTime(QDate(2026, 11, 12), QTime(14, 2));
	CHECK(DeviceBytes::keep(device, local, QStringLiteral("/data/x.bin"), readAt).isEmpty());
	CHECK(QFile::exists(device + QStringLiteral("/.device-bytes/data/x.bin.json")));
	const auto record = DeviceBytes::find(local);
	CHECK(record && record->devicePath == QStringLiteral("/data/x.bin") && record->size == 8 && record->readAt == readAt);
	// A copy outside the device's folder is not kept; one without a record has none.
	CHECK(!DeviceBytes::keep(device, folder + QStringLiteral("/elsewhere.bin"), QStringLiteral("/e"), readAt).isEmpty());
	CHECK(!DeviceBytes::find(device + QStringLiteral("/data/other.bin")));

	const auto lookup = DeviceBytes::lookup();
	FileContent content;
	content.setReferenceLookup(&lookup);
	content.setLocalFile(local);
	CHECK(content.hasReference() && content.referenceDiffers() == 0 && content.referenceLabel().contains(QStringLiteral("as read")));
	content.setEditing(true);
	CHECK(content.overwrite(1, QByteArray("x")) && content.referenceDiffers() == 1 && content.differsFromReference(1) &&
	      content.referenceByte(1) == 'B' && !content.differsFromReference(0));
	// Saved here, still other than the device's; read again from disk, still.
	CHECK(content.save().isEmpty() && content.referenceDiffers() == 1 && !content.modified());
	CHECK(content.reload() && content.hasReference() && content.referenceDiffers() == 1);
	// Discard: the device's count follows the bytes back.
	content.setEditing(true);
	CHECK(content.overwrite(2, QByteArray("zz")) && content.referenceDiffers() == 3);
	content.discard();
	CHECK(content.referenceDiffers() == 1 && content.bytes() == QByteArray("AxCDEFGH"));
	// Restore: every byte the device's, as one step, then saved like an edit.
	content.setEditing(true);
	CHECK(content.overwrite(5, QByteArray("y")) && content.referenceDiffers() == 2);
	CHECK(content.restoreReference().isEmpty() && content.referenceDiffers() == 0 &&
	      content.bytes() == QByteArray("ABCDEFGH") && content.editedBytes() == 1);
	content.history()->undo();
	CHECK(content.referenceDiffers() == 2 && content.bytes() == QByteArray("AxCDEyGH"));
	content.history()->redo();
	CHECK(!content.restoreReference().isEmpty() && content.save().isEmpty());
	{
		QFile saved(local);
		CHECK(saved.open(QIODevice::ReadOnly) && saved.readAll() == QByteArray("ABCDEFGH"));
	}
	// The device's bytes changed behind the record: not known, never "the same".
	CHECK(write(device + QStringLiteral("/.device-bytes/data/x.bin"), QByteArray("ABCDEFGZ")));
	CHECK(content.reload() && !content.hasReference() && content.referenceDiffers() == 0 &&
	      !content.restoreReference().isEmpty());
	// Another device path that names the same copy: not this record.
	CHECK(write(device + QStringLiteral("/.device-bytes/data/x.bin"), QByteArray("ABCDEFGH")));
	FileContent other;
	other.setReferenceLookup(&lookup);
	other.setDevicePath(QStringLiteral("/data/x_bin"));
	other.setLocalFile(local);
	CHECK(other.loaded() && !other.hasReference());
	FileContent same;
	same.setReferenceLookup(&lookup);
	same.setDevicePath(QStringLiteral("/data/x.bin"));
	same.setLocalFile(local);
	CHECK(same.hasReference());
	// Forgotten: no record left.
	DeviceBytes::forget(local);
	CHECK(!DeviceBytes::find(local) && !QFile::exists(device + QStringLiteral("/.device-bytes/data/x.bin.json")));
	// Without a lookup there is no layer at all.
	FileContent plain;
	plain.setLocalFile(local);
	CHECK(plain.loaded() && !plain.hasReference());
}

// A corrupt local size must never truncate to an apparently valid record or
// undergo an out-of-range floating-point-to-integer conversion.
void deviceRecordSizes(const QString& folder)
{
	using telemetry::ux::DeviceBytes;
	const auto device = folder + QStringLiteral("/record-sizes");
	const auto local = device + QStringLiteral("/empty.bin");
	const auto bytesFile = device + QStringLiteral("/.device-bytes/empty.bin");
	const auto metadata = bytesFile + QStringLiteral(".json");
	CHECK(DeviceBytes::keepBytes(device, local, QStringLiteral("/empty.bin"), {},
	                            QDateTime::currentDateTime()).isEmpty());
	QFile meta(metadata);
	CHECK(meta.open(QIODevice::ReadOnly));
	const auto saved = meta.readAll();
	meta.close();
	const auto object = QJsonDocument::fromJson(saved).object();
	const auto writeSize = [&](const QByteArray& size) {
		auto record = object;
		record.remove(QStringLiteral("size"));
		auto json = QJsonDocument(record).toJson(QJsonDocument::Compact);
		json.chop(1);
		json += ",\"size\":" + size + '}';
		QFile out(metadata);
		return out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(json) == json.size();
	};
	for (const auto* invalid : {"0.5", "-0.5", "-1", "1e100", "-1e100", "9223372036854775808",
	                           "-9223372036854775809", "\"0\"", "true", "null", "[]", "{}"}) {
		CHECK(writeSize(invalid));
		CHECK(!DeviceBytes::find(local) && !DeviceBytes::reference(local));
	}
	for (const auto* valid : {"0", "0.0", "0e0"}) {
		CHECK(writeSize(valid));
		const auto record = DeviceBytes::find(local);
		CHECK(record && record->size == 0 && DeviceBytes::reference(local));
	}
	CHECK(meta.open(QIODevice::WriteOnly | QIODevice::Truncate) && meta.write(saved) == saved.size());
	meta.close();
	CHECK(DeviceBytes::find(local));
}

// Open: the viewer's tab is there before the first byte, reading; it then
// shows the file, or says why it could not be read.
void openInViewer(qt::ConnectionSession& session, DeviceFilesModel& files, const QString& folder)
{
	using telemetry::ux::FileContent;
	using telemetry::ux::OpenFiles;
	DeviceFileTransfers transfers(&session);
	OpenFiles open;
	const auto large = files.indexOfPath(QStringLiteral("/logs/large.bin"));
	const auto local = folder + QStringLiteral("/open/large.bin");
	const auto row = transfers.openIn(&open, QStringLiteral("/logs/large.bin"),
	                                  files.data(large, DeviceFilesModel::FileIndexRole).toInt(),
	                                  largeBytes.size(), local);
	CHECK(row >= 0 && open.count() == 1 && open.rowOf(local) == 0);
	auto* content = open.contentFor(local);
	CHECK(content && content->loading() && !content->loaded());
	CHECK(open.data(open.index(0), OpenFiles::LoadingRole).toBool());
	CHECK(transfers.data(transfers.index(row), DeviceFileTransfers::OpeningRole).toBool());
	bool sawProgress = false;
	QElapsedTimer reading;
	reading.start();
	CHECK(await([&] {
		sawProgress = sawProgress || (content->loading() && content->progress() > 0 && content->progress() < 1);
		return !content->loading();
	}));
	// Progress is published at most every 500 ms; a quicker read shows none between.
	CHECK((sawProgress || reading.elapsed() < 500) && content->loaded() && content->size() == largeBytes.size() &&
	      content->problem().isEmpty());
	// Shown, with nothing to add: the tab says it all, and the row has left.
	CHECK(transfers.rowCount() == 0);
	CHECK(!open.data(open.index(0), OpenFiles::LoadingRole).toBool());
	// A finished() handler that clears the list and starts another Open: the
	// row that leaves is the one that ended, never the new one in its place.
	{
		DeviceFileTransfers again(&session);
		OpenFiles shown;
		const auto first = folder + QStringLiteral("/open/first.bin");
		const auto second = folder + QStringLiteral("/open/second.bin");
		const int largeIndex = files.data(large, DeviceFilesModel::FileIndexRole).toInt();
		bool restarted = false;
		QObject::connect(&again, &DeviceFileTransfers::finished, &again,
		                 [&](int, DeviceFileTransfers::State, const QString&) {
			                 if (restarted)
				                 return;
			                 restarted = true;
			                 again.clearFinished();
			                 CHECK(again.openIn(&shown, QStringLiteral("/logs/large.bin"), largeIndex,
			                                    largeBytes.size(), second) >= 0);
		                 });
		CHECK(again.openIn(&shown, QStringLiteral("/logs/large.bin"), largeIndex, largeBytes.size(), first) >= 0);
		CHECK(await([&] { return restarted; }));
		CHECK(again.rowCount() == 1 && again.localFileAt(0) == second);
		auto* secondContent = shown.contentFor(second);
		CHECK(secondContent && await([&] { return !secondContent->loading(); }));
		CHECK(secondContent->loaded() && again.rowCount() == 0);
	}
	// A tab closed before its file came: nothing showed the file, so its row
	// stays as the file's only trace.
	{
		DeviceFileTransfers closing(&session);
		OpenFiles shown;
		const auto closed = folder + QStringLiteral("/open/closed.bin");
		const auto closedRow = closing.openIn(&shown, QStringLiteral("/logs/large.bin"),
		                                      files.data(large, DeviceFilesModel::FileIndexRole).toInt(),
		                                      largeBytes.size(), closed);
		CHECK(closedRow >= 0);
		shown.close(shown.rowOf(closed));
		CHECK(await([&] {
			return closing.rowCount() == 1 &&
			       !closing.data(closing.index(0), DeviceFileTransfers::ActiveRole).toBool();
		}));
		CHECK(closing.rowCount() == 1);
	}
	// Not in a device's folder (open/ is not logs/): no device's layer.
	CHECK(!content->hasReference());

	// Kept: read into the device's folder for the viewer, the device's bytes
	// stay beside it, and the tab compares against them at once.
	transfers.setKeepDeviceBytes(true);
	open.setReferenceLookup(telemetry::ux::DeviceBytes::lookup());
	const auto deviceFolder = folder + QStringLiteral("/Device [1]");
	const auto kept = DeviceFileTransfers::localPathFor(deviceFolder, QStringLiteral("/logs/large.bin"));
	CHECK(transfers.openIn(&open, QStringLiteral("/logs/large.bin"), files.data(large, DeviceFilesModel::FileIndexRole).toInt(),
	                       largeBytes.size(), kept, deviceFolder) >= 0);
	auto* keptContent = open.contentFor(kept);
	CHECK(keptContent && await([&] { return !keptContent->loading(); }));
	CHECK(keptContent->loaded() && keptContent->hasReference() && keptContent->referenceDiffers() == 0);
	const auto record = telemetry::ux::DeviceBytes::find(kept);
	CHECK(record && record->devicePath == QStringLiteral("/logs/large.bin") &&
	      record->size == static_cast<qint64>(largeBytes.size()) &&
	      QFileInfo(record->bytesFile).absolutePath().endsWith(QStringLiteral("Device [1]/.device-bytes/logs")));
	open.close(open.rowOf(kept));
	// A plain download over that copy keeps no record and leaves none.
	const auto plainRow = transfers.download(QStringLiteral("/logs/large.bin"),
	                                         files.data(large, DeviceFilesModel::FileIndexRole).toInt(),
	                                         largeBytes.size(), kept);
	CHECK(plainRow >= 0 && await([&] { return !transfers.data(transfers.index(plainRow), DeviceFileTransfers::ActiveRole).toBool(); }));
	CHECK(!telemetry::ux::DeviceBytes::find(kept));
	// A device's folder that does not hold the copy: none kept, and the row says why.
	const auto wrongRow = transfers.openIn(&open, QStringLiteral("/logs/large.bin"),
	                                       files.data(large, DeviceFilesModel::FileIndexRole).toInt(), largeBytes.size(), kept,
	                                       folder + QStringLiteral("/Elsewhere"));
	auto* wrong = open.contentFor(kept);
	CHECK(wrongRow >= 0 && wrong && await([&] { return !wrong->loading(); }));
	CHECK(wrong->loaded() && !wrong->hasReference() && !telemetry::ux::DeviceBytes::find(kept) &&
	      transfers.data(transfers.index(wrongRow), DeviceFileTransfers::ResultRole)
	          .toString()
	          .startsWith(QStringLiteral("Opened · the device's bytes were not kept")));
	open.close(open.rowOf(kept));

	// A copy that cannot be written: the tab says why, and no reading is left.
	const auto blocker = folder + QStringLiteral("/open-blocked");
	{
		QFile file(blocker);
		CHECK(file.open(QIODevice::WriteOnly));
	}
	const auto events = files.indexOfPath(QStringLiteral("/logs/events.csv"));
	const auto blockedLocal = blocker + QStringLiteral("/events.csv");
	CHECK(transfers.openIn(&open, QStringLiteral("/logs/events.csv"),
	                       files.data(events, DeviceFilesModel::FileIndexRole).toInt(), eventsBytes.size(),
	                       blockedLocal) >= 0);
	auto* failed = open.contentFor(blockedLocal);
	CHECK(failed && await([&] {
		return !failed->loading();
	}));
	CHECK(!failed->loaded() && failed->problem().startsWith(QStringLiteral("events.csv was not read: Could not write")));

	// Cancel while reading: the read stops; the host closes the tab.
	const auto cancelLocal = folder + QStringLiteral("/open/again.bin");
	CHECK(transfers.openIn(&open, QStringLiteral("/logs/large.bin"),
	                       files.data(large, DeviceFilesModel::FileIndexRole).toInt(), largeBytes.size(),
	                       cancelLocal) >= 0);
	transfers.cancelFor(cancelLocal);
	auto* cancelled = open.contentFor(cancelLocal);
	CHECK(cancelled && await([&] {
		return !cancelled->loading();
	}));
	CHECK(!cancelled->loaded() && transfers.activeCount() == 0);
	open.close(open.rowOf(cancelLocal));
	CHECK(open.count() == 2 && open.rowOf(cancelLocal) < 0);
}

void destroyedMidway(qt::ConnectionSession& session, DeviceFilesModel& files, const QString& folder)
{
	auto transfers = std::make_unique<DeviceFileTransfers>(&session);
	const auto large = files.indexOfPath(QStringLiteral("/logs/large.bin"));
	const auto row = transfers->download(QStringLiteral("/logs/large.bin"),
	                                     files.data(large, DeviceFilesModel::FileIndexRole).toInt(),
	                                     largeBytes.size(), folder + QStringLiteral("/orphan.bin"));
	CHECK(await([&] {
		return transfers->data(transfers->index(row), DeviceFileTransfers::ReceivedRole).toULongLong() > 20000;
	}));
	transfers.reset(); // Its reader still has a request in flight; the session keeps it.
	QElapsedTimer settle;
	settle.start();
	while (settle.elapsed() < 500) {
		QCoreApplication::processEvents();
		QThread::msleep(1);
	}
	CHECK(session.filesSupported() && !QFile::exists(folder + QStringLiteral("/orphan.bin")));
	// The session still works: the list reads again.
	files.refresh();
	CHECK(await([&] {
		return !files.loading();
	}));
	CHECK(files.fileCount() == 4 && files.problem().isEmpty());
}

// The session runs only when it has work: while the device keeps a piece back
// it publishes nothing at all. The row is published on its own clock all the
// same, as a view would re-read it: the rate once it can be trusted, then,
// three seconds after the last byte, that the device is awaited (SDK-2b).
void stalledTransferStaysLive(Peer& peer, qt::ConnectionSession& session, DeviceFilesModel& files,
                              const QString& folder)
{
	DeviceFileTransfers transfers(&session);
	const auto large = files.indexOfPath(QStringLiteral("/logs/large.bin"));
	const auto local = folder + QStringLiteral("/stalled.bin");
	const auto row = transfers.download(QStringLiteral("/logs/large.bin"),
	                                    files.data(large, DeviceFilesModel::FileIndexRole).toInt(),
	                                    largeBytes.size(), local);
	const auto received = [&] {
		return transfers.data(transfers.index(row), DeviceFileTransfers::ReceivedRole).toULongLong();
	};
	CHECK(await([&] { return received() > 20000; }));
	peer.hold = true;
	int published = 0, progressed = 0;
	QString shown;
	bool shownRate = false;
	QObject::connect(&transfers, &QAbstractItemModel::dataChanged, &transfers, [&](const QModelIndex& from) {
		++published;
		if (from.row() != row)
			return;
		shown = transfers.data(from, DeviceFileTransfers::FiguresRole).toString();
		shownRate = shownRate || shown.contains(QStringLiteral("/s"));
	});
	QObject::connect(&session, &qt::ConnectionSession::progressed, &transfers, [&] { ++progressed; });
	// The piece already on its way when the device stopped may still land.
	QElapsedTimer settle;
	settle.start();
	CHECK(await([&] { return settle.elapsed() >= 200; }));
	const auto stopped = received();
	published = progressed = 0;
	shownRate = false;
	QElapsedTimer held;
	held.start();
	const bool waiting = await([&] { return shown.contains(QStringLiteral("waiting for the device")); }, 6000);
	const auto waited = held.elapsed();
	std::printf("Device files stalled transfer: %d publications and %d session progress in %lld ms held; "
	            "rate shown %d; waiting shown %d\n",
	            published, progressed, static_cast<long long>(waited), shownRate ? 1 : 0, waiting ? 1 : 0);
	CHECK(received() == stopped && progressed == 0);
	// The row keeps being published while held and comes to "waiting"; whether
	// a rate shows first depends on the timer's phase (Linux CI went straight to
	// waiting), so it is printed, not required.
	CHECK(waiting && waited < 4000 && published >= 3);
	peer.hold = false;
	peer.read();
	CHECK(ended(transfers, row) == DeviceFileTransfers::State::Saved && sameBytes(local, largeBytes));
	// Nothing runs: the row is not published again.
	published = 0;
	QElapsedTimer quiet;
	quiet.start();
	CHECK(await([&] { return quiet.elapsed() >= 800; }));
	CHECK(published == 0);
	transfers.clearFinished();
}

// The viewers' reading of a local file: CSV as a table, text, anything as hex.
void fileContent(const QString& folder)
{
	using telemetry::ux::FileContent;
	using telemetry::ux::FileHexModel;
	using telemetry::ux::FileTableModel;
	const auto write = [&](const char* name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + QLatin1String(name);
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size());
		return path;
	};
	const QByteArray csvBytes =
	    "time_ms,event,note\r\n0,start,\"a, quoted \"\"note\"\"\"\n250,sample,\n500,threshold";
	FileContent csv;
	csv.setLocalFile(write("table.csv", csvBytes));
	CHECK(csv.loaded() && csv.textual() && csv.tabular() && csv.format() == QStringLiteral("Table"));
	CHECK(csv.table()->columnCount() == 3 && csv.table()->rowCount() == 3);
	CHECK(csv.table()->headerData(2, Qt::Horizontal).toString() == QStringLiteral("note"));
	CHECK(csv.table()->index(0, 2).data().toString() == QStringLiteral("a, quoted \"note\""));
	CHECK(csv.table()->index(2, 2).data().toString().isEmpty()); // a short row is padded
	auto* table = qobject_cast<FileTableModel*>(csv.table());
	CHECK(table && table->numeric(0) && !table->numeric(1) && !table->numeric(2));
	CHECK(csv.hex()->rowCount() == (csvBytes.size() + 15) / 16 && csv.size() == qulonglong(csvBytes.size()));

	FileContent text;
	text.setLocalFile(write("note.txt", "line one\nline two\n"));
	CHECK(text.textual() && !text.tabular() && text.format() == QStringLiteral("Text") &&
	      text.text() == QStringLiteral("line one\nline two\n"));

	QByteArray bytes;
	for (int i = 0; i < 40; ++i)
		bytes += char(i);
	FileContent binary;
	binary.setLocalFile(write("data.bin", bytes));
	CHECK(binary.loaded() && !binary.textual() && binary.format() == QStringLiteral("Binary"));
	CHECK(binary.hex()->rowCount() == 3);
	CHECK(binary.hex()->index(0, 0).data(FileHexModel::AsciiRole).toString() == QString(16, QLatin1Char('.')));
	CHECK(binary.hex()->index(1, 0).data(FileHexModel::OffsetRole).toString() == QStringLiteral("00000010"));
	CHECK(binary.hex()->index(1, 0).data(FileHexModel::BytesRole).toString().startsWith(QStringLiteral("10 11 12 ")));
	CHECK(binary.hex()->index(2, 0).data(FileHexModel::AsciiRole).toString() == QStringLiteral(" !\"#$%&'"));

	// An open quote is not a table, but it is still text.
	FileContent broken;
	broken.setLocalFile(write("broken.csv", "a,b\n\"open,1\n"));
	CHECK(broken.textual() && !broken.tabular() && broken.format() == QStringLiteral("Text"));
	// The device's name can say CSV where the local copy's does not.
	FileContent named;
	named.setLocalFile(write("plain.txt", "a,b\n1,2\n"));
	CHECK(!named.tabular());
	named.setDevicePath(QStringLiteral("/logs/plain.csv"));
	CHECK(named.tabular() && named.table()->rowCount() == 1);
	FileContent missing;
	missing.setLocalFile(folder + QStringLiteral("/none.bin"));
	CHECK(!missing.loaded() && !missing.problem().isEmpty());

	// The open files: the same copy again is the same row, read anew; Close
	// removes it.
	telemetry::ux::OpenFiles open;
	const auto csvPath = folder + QStringLiteral("/table.csv");
	CHECK(open.open(csvPath, QStringLiteral("/logs/table.csv")) == 0);
	CHECK(open.open(folder + QStringLiteral("/data.bin"), QStringLiteral("/data/data.bin")) == 1);
	CHECK(open.open(csvPath, QStringLiteral("/logs/table.csv")) == 0 && open.count() == 2);
	CHECK(open.data(open.index(0), telemetry::ux::OpenFiles::NameRole).toString() == QStringLiteral("table.csv"));
	auto* first = qobject_cast<FileContent*>(
	    open.data(open.index(0), telemetry::ux::OpenFiles::ContentRole).value<QObject*>());
	CHECK(first && first->tabular() && first->devicePath() == QStringLiteral("/logs/table.csv"));
	open.close(0);
	CHECK(open.count() == 1 &&
	      open.data(open.index(0), telemetry::ux::OpenFiles::NameRole).toString() == QStringLiteral("data.bin"));
}

// A codec: a file whose head says "DEMO" is read into a model and offered
// first; one that claims it and cannot read it says why, and the file stays
// text or hex. Re-reading makes a new model, and a file of another format is
// not offered to it.
void codecs(const QString& folder)
{
	using telemetry::ux::FileCodec;
	using telemetry::ux::FileCodecContext;
	using telemetry::ux::FileContent;
	using telemetry::ux::FileIdentity;
	using telemetry::ux::FileMatch;
	const auto write = [&](const char* name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + QLatin1String(name);
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	int parses = 0;
	QString seenPath;
	telemetry::ux::OpenFiles open;
	open.addCodec(FileCodec{
	    QStringLiteral("Demo"),
	    [&](const FileIdentity& identity) {
		    seenPath = identity.devicePath;
		    return identity.head.startsWith("DEMO") ? FileMatch::Signature : FileMatch::No;
	    },
	    [&](const QByteArray& bytes, const FileCodecContext&, QString& error) -> std::unique_ptr<QObject> {
		    ++parses;
		    if (bytes.size() < 8) {
			    error = QStringLiteral("shorter than its header");
			    return nullptr;
		    }
		    auto model = std::make_unique<QObject>();
		    model->setObjectName(QString::fromLatin1(bytes.mid(4, 4)));
		    return model;
	    },
	    QUrl(QStringLiteral("qrc:/Demo.qml"))});

	const auto good = write("good.demo", "DEMOabcd\x01\x02");
	const int row = open.open(good, QStringLiteral("/data/good.demo"));
	auto* content = open.contentFor(good);
	CHECK(content && content->loaded() && parses == 1 && seenPath == QStringLiteral("/data/good.demo"));
	CHECK(content->decoded() && content->decoded()->objectName() == QStringLiteral("abcd"));
	CHECK(content->decoded()->parent() == content && content->codecName() == QStringLiteral("Demo"));
	CHECK(content->format() == QStringLiteral("Demo") && content->codecProblem().isEmpty());
	CHECK(content->codecView() == QUrl(QStringLiteral("qrc:/Demo.qml")));
	// Hex stays on offer under the codec's view.
	CHECK(content->hex()->rowCount() == 1);

	// Read again: a new model; the old one goes once the views had their turn.
	QPointer<QObject> before = content->decoded();
	write("good.demo", "DEMOwxyz");
	CHECK(open.open(good, QStringLiteral("/data/good.demo")) == row && parses == 2);
	CHECK(content->decoded() && content->decoded() != before.data() &&
	      content->decoded()->objectName() == QStringLiteral("wxyz"));
	CHECK(!before.isNull()); // not under a view that may still hold it
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	CHECK(before.isNull());

	// Claimed and not readable: the reason, and the file as text.
	const auto bad = write("bad.demo", "DEMO");
	open.open(bad, QStringLiteral("/data/bad.demo"));
	auto* broken = open.contentFor(bad);
	CHECK(broken && broken->loaded() && !broken->decoded() && parses == 3);
	CHECK(broken->codecProblem() == QStringLiteral("Not a valid Demo file: shorter than its header"));
	CHECK(broken->format() == QStringLiteral("Text") && broken->codecName().isEmpty());

	// Another format is never parsed by it.
	const auto other = write("other.bin", QByteArray("\x00\x01\x02", 3));
	open.open(other);
	CHECK(open.contentFor(other) && !open.contentFor(other)->decoded() && parses == 3 &&
	      open.contentFor(other)->format() == QStringLiteral("Binary"));

	// A content outside OpenFiles knows no codecs.
	FileContent alone;
	alone.setLocalFile(good);
	CHECK(alone.loaded() && !alone.decoded() && alone.format() == QStringLiteral("Text") && parses == 3);
}

// The device names its files, so no name of its choosing may place a download
// outside the chosen folder or under a name Windows treats specially.
void localPaths(const QString& folder)
{
	const auto lands = [&](const QString& devicePath, const char* expected) {
		return DeviceFileTransfers::localPathFor(folder, devicePath) ==
		       folder + QLatin1Char('/') + QString::fromUtf8(expected);
	};
	CHECK(lands(QStringLiteral("/logs/events.csv"), "logs/events.csv"));
	CHECK(lands(QStringLiteral("/../../outside.txt"), "outside.txt"));
	CHECK(lands(QStringLiteral("/a\\..\\..\\b"), "a/b"));
	CHECK(lands(QStringLiteral("C:/Windows/win.ini"), "C_/Windows/win.ini"));
	CHECK(lands(QStringLiteral("//server/share/x"), "server/share/x"));
	CHECK(lands(QStringLiteral("/CON"), "_CON"));
	CHECK(lands(QStringLiteral("/logs/aux.txt"), "logs/_aux.txt"));
	CHECK(lands(QStringLiteral("/name. . "), "name"));
	CHECK(lands(QStringLiteral("/a<b>c:d\"e|f?g*h"), "a_b_c_d_e_f_g_h"));
	CHECK(lands(QStringLiteral("/x") + QChar(1) + QStringLiteral("y"), "x_y"));
	CHECK(lands(QStringLiteral("/..foo"), "..foo"));
	CHECK(lands(QStringLiteral("/..."), "_"));
	CHECK(lands(QString{}, "file"));
	CHECK(lands(QStringLiteral("/"), "file"));
}

// settings.csv and Settings.csv are one tab where they are one file, and two where they are two: the folder says which.
void capitalsOfFiles(const QString& folder)
{
	const auto holds = [](const QString& in, bool two) {
		const auto one = in + QStringLiteral("/settings.csv"), other = in + QStringLiteral("/Settings.csv");
		const auto put = [](const QString& path, const QByteArray& bytes) { QFile file(path); CHECK(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size()); };
		put(one, "a,1\n");
		put(other, "b,2\n");
		telemetry::ux::OpenFiles open;
		const int first = open.open(one, QStringLiteral("/cfg/settings.csv")), second = open.open(other);
		CHECK(first == 0 && second == (two ? 1 : 0) && open.rowOf(one) == first && open.rowOf(other) == second);
		CHECK(open.contentFor(other)->bytes() == "b,2\n" && open.contentFor(one)->bytes() == (two ? "a,1\n" : "b,2\n"));
		CHECK(open.contentFor(one)->devicePath() == QStringLiteral("/cfg/settings.csv") && open.contentFor(other)->devicePath().isEmpty() == two);
	};
	const auto plain = folder + QStringLiteral("/capitals"), told = folder + QStringLiteral("/capitals apart");
	CHECK(QDir().mkpath(plain));
	holds(plain, capitals::apart(plain));
	const bool two = capitals::makeApart(told);
	if (!two)
		std::printf("  no folder here tells capitals apart\n");
	holds(told, two);
}

// A device listing more files than the tree holds: the first maxFiles are
// shown, in the device's order, and the model says the list was cut.
constexpr std::size_t manyFiles = DeviceFilesModel::maxFiles + 4;
std::array<std::array<char, 16>, manyFiles> manyNames{};
const resource::BytesFile tinyFile{settingsBytes};

template<std::size_t... I>
auto manyEntries(std::index_sequence<I...>)
{
	return resource::FileSystem<manyFiles>{std::array<resource::FileEntry, manyFiles>{
	    resource::file(std::string_view(manyNames[I].data()), tinyFile)...}};
}

void truncatedList()
{
	for (std::size_t i = 0; i < manyFiles; ++i)
		std::snprintf(manyNames[i].data(), manyNames[i].size(), "/many/f%04u", static_cast<unsigned>(i));
	static const auto many = manyEntries(std::make_index_sequence<manyFiles>{});
	Peer peer{many.view()};
	qt::ConnectionSession session;
	DeviceFilesModel files(&session);
	QElapsedTimer took;
	took.start();
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
	const bool listed = await(
	    [&] {
		    return files.available() && !files.loading() && files.fileCount() > 0;
	    },
	    300000);
	if (!listed)
		std::printf("The 4100-file list did not finish in %lld ms\n", static_cast<long long>(took.elapsed()));
	CHECK(listed);
	CHECK(files.truncated() && files.fileCount() == DeviceFilesModel::maxFiles && files.problem().isEmpty());
	const auto folder = files.index(0, 0);
	CHECK(files.data(folder, DeviceFilesModel::FileCountRole).toInt() == DeviceFilesModel::maxFiles);
	const auto last = files.index(DeviceFilesModel::maxFiles - 1, 0, folder);
	CHECK(files.data(last, DeviceFilesModel::PathRole).toString() == QStringLiteral("/many/f4095"));
	CHECK(files.data(last, DeviceFilesModel::SizeKnownRole).toBool());
	std::printf("A list of %zu files cut at %d and examined in %lld ms\n", manyFiles,
	            DeviceFilesModel::maxFiles, static_cast<long long>(took.elapsed()));
	session.disconnect();
	CHECK(await([&] {
		return !files.available() && !files.truncated();
	}));
}

void filesOnly(const QString& folder)
{
	Peer peer{withoutDescriptor.view()};
	qt::ConnectionSession session;
	DeviceFilesModel files(&session);
	// The connection's problems: files only is a warning in the session's
	// words, while it lasts.
	telemetry::ux::LogModel log;
	telemetry::ux::ProblemsModel problems(&log);
	telemetry::ux::SessionProblems watcher(&session, &problems);
	CHECK(problems.count() == 0);
	CHECK(!files.available());
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
	CHECK(await([&] {
		return files.available() && !files.loading() && files.fileCount() == 2;
	}));
	CHECK(session.filesOnly() && !session.ready());
	CHECK(await([&] { return problems.has(QStringLiteral("session.limitation")); }));
	CHECK(problems.warningCount() == 1 && problems.errorCount() == 0 &&
	      problems.data(problems.index(0), telemetry::ux::ProblemsModel::TextRole).toString() == session.limitationText() &&
	      log.count() == 1 && log.newest() == session.limitationText());
	DeviceFileTransfers transfers(&session);
	const auto settings = files.indexOfPath(QStringLiteral("/cfg/settings.csv"));
	const auto local = DeviceFileTransfers::localPathFor(folder + QStringLiteral("/files-only"),
	                                                     QStringLiteral("/cfg/settings.csv"));
	const auto row = transfers.download(QStringLiteral("/cfg/settings.csv"),
	                                    files.data(settings, DeviceFilesModel::FileIndexRole).toInt(),
	                                    settingsBytes.size(), local);
	CHECK(ended(transfers, row) == DeviceFileTransfers::State::Saved && sameBytes(local, settingsBytes));
	session.disconnect();
	CHECK(await([&] {
		return !files.available() && files.fileCount() == 0;
	}));
	// Disconnected on purpose: nothing about that device is wrong any more,
	// and the Log says the problem ended.
	CHECK(problems.count() == 0 && log.newest().startsWith(QStringLiteral("Resolved: ")));
}

// The Log: newest first, bounded, as text oldest first; the filter by words
// and by severity. Problems: keyed, errors before warnings, a new one told
// to the Log once, a repeat silent, resolved by key or by scope.
void eventLogAndProblems(const QString& folder)
{
	using telemetry::ux::LogFilterModel;
	using telemetry::ux::LogModel;
	using telemetry::ux::ProblemsModel;
	using telemetry::ux::Severity;
	LogModel log;
	int added = 0;
	QObject::connect(&log, &LogModel::appended, [&] { ++added; });
	log.append(Severity::Info, QStringLiteral("Connection"), QStringLiteral("Connected to Bench."));
	log.append(Severity::Error, QStringLiteral("Write"), QStringLiteral("The device refused the write."));
	CHECK(log.count() == 2 && log.errorCount() == 1 && added == 2);
	CHECK(log.data(log.index(0), LogModel::TextRole).toString() == QStringLiteral("The device refused the write.") &&
	      log.data(log.index(0), LogModel::ProblemRole).toBool() && !log.data(log.index(1), LogModel::ProblemRole).toBool());
	CHECK(log.newest() == QStringLiteral("The device refused the write."));
	// As text: oldest first, one a line, its time, severity and source.
	const auto lines = log.text().split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	CHECK(lines.size() == 2 && lines[0].contains(QStringLiteral("  Info  Connection  Connected to Bench.")) &&
	      lines[1].contains(QStringLiteral("  Error  Write  The device refused the write.")));
	const auto saved = folder + QStringLiteral("/log.txt");
	CHECK(log.saveTo(saved).isEmpty());
	{
		QFile file(saved);
		CHECK(file.open(QIODevice::ReadOnly | QIODevice::Text) && QString::fromUtf8(file.readAll()) == log.text());
	}
	CHECK(!log.saveTo(folder + QStringLiteral("/no/such/folder/log.txt")).isEmpty());
	// Filtered by words and by severity; Copy takes the rows shown.
	LogFilterModel shown(&log);
	CHECK(shown.rowCount() == 2);
	shown.setText(QStringLiteral("bench"));
	CHECK(shown.rowCount() == 1 && shown.sourceRows() == QVariantList{1});
	shown.setText(QStringLiteral("write"));
	CHECK(shown.rowCount() == 1);
	shown.setText({});
	shown.setMinimumSeverity(Severity::Warning);
	CHECK(shown.rowCount() == 1 && log.text(shown.sourceRows()).contains(QStringLiteral("refused")) &&
	      !log.text(shown.sourceRows()).contains(QStringLiteral("Bench")));
	// Bounded: the oldest leaves first.
	for (int i = 0; i < LogModel::maxEntries; ++i)
		log.append(Severity::Info, QStringLiteral("Test"), QStringLiteral("event %1").arg(i));
	CHECK(log.count() == LogModel::maxEntries && log.errorCount() == 0 &&
	      log.newest() == QStringLiteral("event %1").arg(LogModel::maxEntries - 1));
	log.clear();
	CHECK(log.count() == 0 && log.newest().isEmpty());

	// Problems.
	ProblemsModel problems(&log);
	problems.raise(QStringLiteral("files.capture"), Severity::Warning, QStringLiteral("Transfers"),
	               QStringLiteral("capture.bin was not downloaded."));
	problems.raise(QStringLiteral("session.connection"), Severity::Error, QStringLiteral("Connection"),
	               QStringLiteral("Connection dropped."), QStringLiteral("device"));
	CHECK(problems.count() == 2 && problems.errorCount() == 1 && problems.warningCount() == 1 && log.count() == 2);
	// Errors first.
	CHECK(problems.data(problems.index(0), ProblemsModel::KeyRole).toString() == QStringLiteral("session.connection"));
	// The same again: new words in place, nothing told.
	problems.raise(QStringLiteral("session.connection"), Severity::Error, QStringLiteral("Connection"),
	               QStringLiteral("Connection dropped: timeout."), QStringLiteral("device"));
	CHECK(problems.count() == 2 && log.count() == 2 &&
	      problems.data(problems.index(0), ProblemsModel::TextRole).toString() == QStringLiteral("Connection dropped: timeout."));
	// An Info is not a problem: raised, it is a warning.
	problems.raise(QStringLiteral("watch.unreadable"), Severity::Info, QStringLiteral("Watchlist"),
	               QStringLiteral("3 Fields could not be read."), QStringLiteral("device"));
	CHECK(problems.warningCount() == 2);
	// A warning that becomes an error moves to the errors, silently.
	problems.raise(QStringLiteral("files.capture"), Severity::Error, QStringLiteral("Transfers"),
	               QStringLiteral("capture.bin failed."));
	CHECK(problems.errorCount() == 2 && log.count() == 3 &&
	      problems.data(problems.index(1), ProblemsModel::KeyRole).toString() == QStringLiteral("files.capture"));
	// Resolved by key, then by scope; the Log says each once.
	// What an adapter checks, and what Copy writes.
	CHECK(problems.keys(QStringLiteral("files.")) == QStringList{QStringLiteral("files.capture")} &&
	      problems.keys().size() == 3);
	CHECK(problems.text(QVariantList{1}).contains(QStringLiteral("  Error  Transfers  capture.bin failed.")) &&
	      problems.text().count(QLatin1Char('\n')) == 3);
	problems.resolve(QStringLiteral("files.capture"));
	CHECK(problems.count() == 2 && !problems.has(QStringLiteral("files.capture")) && log.count() == 4 &&
	      log.newest() == QStringLiteral("Resolved: capture.bin failed."));
	problems.resolve(QStringLiteral("files.capture"));
	CHECK(log.count() == 4);
	problems.resolveScope(QStringLiteral("device"));
	CHECK(problems.count() == 0 && log.count() == 6);
}

// The device's folder from its identity file - a files-only device has one
// too: "<name> [<id>]" with the name made a plain local name; the same folder
// renamed when the device is, unless a file in it is open; the id alone for a
// device without a name; the connection's label without an identity.
void identityFolders(const QString& folder)
{
	namespace id = telemetry::protocol::identity;
	std::array<std::byte, id::writtenBytes> bytes{};
	std::size_t size = 0;
	const auto serve = [&](std::string_view name) {
		size = id::write(id::Identity{"UNIT-7", name, "Bench", "2.0"}, bytes);
		CHECK(size > 0);
	};
	serve("Stand: A/B");
	const resource::BytesFile events{eventsBytes};
	// The device's side, written with the wire's own encoder: it borrows the
	// array and its size, and each serve() rewrites them in place.
	class IdentityProvider {
	public:
		IdentityProvider(const std::array<std::byte, id::writtenBytes>& bytes, const std::size_t& size) noexcept
		    : bytes_(bytes), size_(size)
		{}
		[[nodiscard]] resource::FileSize size() const noexcept { return static_cast<resource::FileSize>(size_); }
		[[nodiscard]] resource::ReadResult read(resource::Cursor cursor, resource::Output output) const noexcept
		{
			if (cursor > size_)
				return {resource::Status::InvalidCursor, cursor};
			const auto count = std::min<std::size_t>(output.size(), size_ - static_cast<std::size_t>(cursor));
			std::copy_n(bytes_.begin() + static_cast<std::ptrdiff_t>(cursor), count, output.begin());
			return {resource::Status::Ok, cursor + count, static_cast<std::uint32_t>(count), cursor + count == size_};
		}

	private:
		const std::array<std::byte, id::writtenBytes>& bytes_;
		const std::size_t& size_;
	};
	const IdentityProvider provider(bytes, size);
	const auto table = resource::filesystem(resource::file(id::path, provider), resource::file("/logs/events.csv", events));
	Peer peer{table.view()};
	qt::ConnectionSession session;
	DeviceFileTransfers transfers(&session);
	const auto root = folder + QStringLiteral("/identity");
	const auto connect = [&] {
		CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
		CHECK(await([&] {
			return session.identityState() == qt::ConnectionSession::IdentityState::Known;
		}));
		CHECK(session.filesOnly() && session.deviceId() == QStringLiteral("UNIT-7"));
	};
	const auto exists = [&](const char* name) {
		return QFileInfo(root + QLatin1Char('/') + QString::fromUtf8(name)).isDir();
	};

	connect();
	CHECK(transfers.deviceFolder(root, QStringLiteral("/Fallback")) == root + QStringLiteral("/Stand_ A_B [UNIT-7]"));
	CHECK(exists("Stand_ A_B [UNIT-7]"));
	session.disconnect();

	// Renamed on the device: the same folder under the new name.
	serve("Bench");
	connect();
	CHECK(transfers.deviceFolder(root, QStringLiteral("/Fallback")) == root + QStringLiteral("/Bench [UNIT-7]"));
	CHECK(exists("Bench [UNIT-7]") && !exists("Stand_ A_B [UNIT-7]"));
	session.disconnect();

	// A file of it open in a viewer keeps the folder where it is.
	const auto copy = root + QStringLiteral("/Bench [UNIT-7]/logs/events.csv");
	QDir().mkpath(QFileInfo(copy).path());
	{
		QFile file(copy);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("a,b\n1,2\n") > 0);
	}
	telemetry::ux::OpenFiles viewer;
	viewer.open(copy, QStringLiteral("/logs/events.csv"));
	serve("Third");
	connect();
	CHECK(transfers.deviceFolder(root, QStringLiteral("/Fallback"), &viewer) == root + QStringLiteral("/Bench [UNIT-7]"));
	CHECK(!exists("Third [UNIT-7]"));
	viewer.close(0);
	CHECK(transfers.deviceFolder(root, QStringLiteral("/Fallback"), &viewer) == root + QStringLiteral("/Third [UNIT-7]"));
	CHECK(QFileInfo::exists(root + QStringLiteral("/Third [UNIT-7]/logs/events.csv")));
	session.disconnect();

	// No name: the id alone, still the same folder.
	serve("");
	connect();
	CHECK(transfers.deviceFolder(root, QStringLiteral("/Fallback")) == root + QStringLiteral("/UNIT-7"));
	CHECK(exists("UNIT-7") && !exists("Third [UNIT-7]"));
	session.disconnect();
	CHECK(await([&] {
		return session.identityState() == qt::ConnectionSession::IdentityState::Absent;
	}));

	// No identity: the connection's label.
	Peer plain{withoutDescriptor.view()};
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), plain.listener.serverPort()));
	CHECK(await([&] {
		return session.filesOnly();
	}));
	CHECK(session.identityState() == qt::ConnectionSession::IdentityState::Absent);
	CHECK(transfers.deviceFolder(root, QStringLiteral("/TCP · 10.0.0.5:5577")) ==
	      root + QStringLiteral("/TCP · 10.0.0.5_5577"));
	session.disconnect();
}
} // namespace

// The Text and Table views' models: lines at every kind of line break, Find
// from the reader's line with its wrap words, Go to line; a table sorted by
// heading - words in natural order, numbers as numbers, empty cells last -
// filtered, searched and copied; and a text of 10 MB, timed.
void textAndTable()
{
	using telemetry::ux::FileTableModel;
	using telemetry::ux::TableRowsModel;
	using telemetry::ux::TextLinesModel;
	TextLinesModel lines;
	lines.setText(QStringLiteral("alpha\r\nbeta\rgamma\n"));
	CHECK(lines.lineCount() == 3 && lines.lineText(0) == QStringLiteral("alpha") &&
	      lines.lineText(1) == QStringLiteral("beta") && lines.lineText(2) == QStringLiteral("gamma") &&
	      lines.longestLine() == 5);
	CHECK(lines.data(lines.index(1), TextLinesModel::NumberRole).toInt() == 2);
	CHECK(lines.linesText(0, 1) == QStringLiteral("alpha\nbeta") && lines.linesText(-5, 99).count(QLatin1Char('\n')) == 2);
	CHECK(lines.lineFor(QStringLiteral("2")) == 1 && lines.lineFor(QStringLiteral(" end ")) == 2 &&
	      lines.lineFor(QStringLiteral("0")) == -1 && lines.lineFor(QStringLiteral("4")) == -1 &&
	      lines.lineFor(QStringLiteral("two")) == -1);
	// "a" ignoring case: alpha 2, beta 1, gamma 2.
	CHECK(lines.find(QStringLiteral("A"), false, true, 0).isEmpty() && lines.matchCount() == 5 &&
	      lines.matchIndex() == 1 && lines.matchLine() == 0);
	CHECK(lines.data(lines.index(2), TextLinesModel::MatchesRole).toList().size() == 2 &&
	      lines.data(lines.index(0), TextLinesModel::CurrentRole).toInt() == 0);
	for (int i = 0; i < 4; ++i)
		CHECK(lines.find(QStringLiteral("A"), false, true, lines.matchLine()).isEmpty());
	CHECK(lines.matchIndex() == 5 && lines.matchLine() == 2);
	CHECK(lines.find(QStringLiteral("A"), false, true, lines.matchLine()) == QStringLiteral("Wrapped to the start") &&
	      lines.matchIndex() == 1);
	CHECK(lines.find(QStringLiteral("A"), false, false, lines.matchLine()) == QStringLiteral("Wrapped to the end") &&
	      lines.matchIndex() == 5);
	// The reader moved to another line: Next goes on from there, not from the match.
	CHECK(lines.find(QStringLiteral("A"), false, true, 1).isEmpty() && lines.matchLine() == 1);
	// A new text starts from the reader's line: beta, from line 3, wraps.
	CHECK(lines.find(QStringLiteral("beta"), false, true, 2) == QStringLiteral("Wrapped to the start") &&
	      lines.matchLine() == 1);
	CHECK(lines.find(QStringLiteral("A"), true, true, 0) == QStringLiteral("Not found") && lines.matchCount() == 0);
	lines.clearFind();
	CHECK(lines.matchCount() == 0 && lines.data(lines.index(0), TextLinesModel::MatchesRole).toList().isEmpty());
	lines.setText(QString());
	CHECK(lines.lineCount() == 1 && lines.lineText(0).isEmpty());
	lines.setText(QStringLiteral("one\n"));
	CHECK(lines.lineCount() == 1);

	// Next/Previous visit exactly the non-overlapping counted/highlighted
	// matches: "aaaa" contains two "aa" matches, never an unnumbered hit at 1.
	{
		TextLinesModel overlap;
		overlap.setText(QStringLiteral("aaaa"));
		CHECK(overlap.find(QStringLiteral("aa"), true, true, 0).isEmpty() && overlap.matchCount() == 2 &&
		      overlap.matchIndex() == 1 && overlap.data(overlap.index(0), TextLinesModel::CurrentRole).toInt() == 0);
		CHECK(overlap.data(overlap.index(0), TextLinesModel::MatchesRole).toList() ==
		      QVariantList({QVariantList{0, 2}, QVariantList{2, 2}}));
		CHECK(overlap.find(QStringLiteral("aa"), true, true, 0).isEmpty() && overlap.matchIndex() == 2 &&
		      overlap.data(overlap.index(0), TextLinesModel::CurrentRole).toInt() == 2);
		CHECK(overlap.find(QStringLiteral("aa"), true, false, 0).isEmpty() && overlap.matchIndex() == 1);
		CHECK(overlap.find(QStringLiteral("aa"), true, false, 0) == QStringLiteral("Wrapped to the end") &&
		      overlap.matchIndex() == 2);
		CHECK(overlap.find(QStringLiteral("aa"), true, true, 0) == QStringLiteral("Wrapped to the start") &&
		      overlap.matchIndex() == 1);
		overlap.setText(QStringLiteral("aAaA"));
		CHECK(overlap.find(QStringLiteral("AA"), false, false, 0).isEmpty() && overlap.matchCount() == 2 &&
		      overlap.matchIndex() == 2 && overlap.data(overlap.index(0), TextLinesModel::CurrentRole).toInt() == 2);
		CHECK(overlap.find(QStringLiteral("AA"), false, false, 0).isEmpty() && overlap.matchIndex() == 1);
		CHECK(overlap.find(QStringLiteral("AA"), true, true, 0) == QStringLiteral("Not found") &&
		      overlap.matchCount() == 0 && overlap.matchIndex() == 0);
	}

	// A log of about 10 MB: split and searched at once.
	QString big;
	big.reserve(10 * 1024 * 1024);
	for (int i = 0; big.size() < 10 * 1024 * 1024; ++i)
		big += QStringLiteral("2026-11-12 12:00:%1 INFO sample %2 value=%3\n").arg(i % 60, 2, 10, QLatin1Char('0')).arg(i).arg(i * 7);
	QElapsedTimer timer;
	timer.start();
	lines.setText(big);
	const auto splitMs = timer.restart();
	CHECK(lines.find(QStringLiteral("sample 123456 "), false, true, 0).isEmpty() && lines.matchCount() == 1);
	const auto findMs = timer.elapsed();
	std::printf("A text of %lld bytes, %d lines: split in %lld ms, searched in %lld ms\n",
	            static_cast<long long>(big.size()), lines.lineCount(), static_cast<long long>(splitMs),
	            static_cast<long long>(findMs));
	CHECK(lines.lineCount() > 200000 && lines.matchLine() == 123456);

	// Past the cap: every line holds a match, more than are counted; Next from
	// a line far past the cap finds it there, without wrapping, and says
	// nothing of its number among the matches.
	{
		QString many;
		for (int i = 0; i < 150000; ++i)
			many += QStringLiteral("x\n");
		TextLinesModel crowded;
		crowded.setText(many);
		CHECK(crowded.find(QStringLiteral("x"), false, true, 0).isEmpty() && crowded.matchesCapped() &&
		      crowded.matchCount() == TextLinesModel::maxMatches);
		CHECK(crowded.find(QStringLiteral("x"), false, true, 149000).isEmpty() && crowded.matchLine() == 149000 &&
		      crowded.matchIndex() == 0);
		CHECK(crowded.find(QStringLiteral("x"), false, true, crowded.matchLine()).isEmpty() &&
		      crowded.matchLine() == 149001);
		CHECK(crowded.data(crowded.index(149500), TextLinesModel::MatchesRole).toList().size() == 1);
		// The uncached tail follows the same non-overlapping order, both ways.
		crowded.setText(QStringLiteral("aaaa\n").repeated(TextLinesModel::maxMatches / 2 + 2));
		constexpr auto last = TextLinesModel::maxMatches / 2 + 1;
		CHECK(crowded.find(QStringLiteral("aa"), true, true, last).isEmpty() && crowded.matchesCapped() &&
		      crowded.matchCount() == TextLinesModel::maxMatches && crowded.matchIndex() == 0 &&
		      crowded.matchLine() == last && crowded.data(crowded.index(last), TextLinesModel::CurrentRole).toInt() == 0);
		CHECK(crowded.find(QStringLiteral("aa"), true, true, last).isEmpty() && crowded.matchIndex() == 0 &&
		      crowded.data(crowded.index(last), TextLinesModel::CurrentRole).toInt() == 2);
		CHECK(crowded.find(QStringLiteral("aa"), true, false, last).isEmpty() &&
		      crowded.data(crowded.index(last), TextLinesModel::CurrentRole).toInt() == 0);
		CHECK(crowded.find(QStringLiteral("aa"), true, false, last).isEmpty() && crowded.matchLine() == last - 1 &&
		      crowded.data(crowded.index(last - 1), TextLinesModel::CurrentRole).toInt() == 2);
	}
	// A line of 30000 characters shows its first 10000 and says how many more;
	// Copy takes it whole.
	{
		TextLinesModel wide;
		wide.setText(QString(30000, QLatin1Char('a')) + QStringLiteral("\nshort\tline\n"));
		CHECK(wide.data(wide.index(0), TextLinesModel::TextRole).toString().size() == TextLinesModel::maxShownChars &&
		      wide.data(wide.index(0), TextLinesModel::HiddenRole).toInt() == 20000 &&
		      wide.lineText(0).size() == 30000 && wide.longestLine() == TextLinesModel::maxShownChars);
		// A tab reaches the next multiple of eight columns.
		TextLinesModel tabbed;
		tabbed.setText(QStringLiteral("a\tb\n"));
		CHECK(tabbed.longestLine() == 9);
		// No more marks drawn on a line than the cap.
		CHECK(wide.find(QStringLiteral("a"), true, true, 0).isEmpty() &&
		      wide.data(wide.index(0), TextLinesModel::MatchesRole).toList().size() == TextLinesModel::maxDrawnPerLine);
	}

	FileTableModel table;
	CHECK(table.setText(QStringLiteral("name,value\nitem 10,5\nitem 2,10\nitem 1,\n\"a, b\",7\n")));
	TableRowsModel rows(&table);

	// Find's notification is a public direct-callback boundary. A receiver may
	// abandon/reload/filter the query or its owner without returning an old cell.
	{
		FileTableModel source;
		CHECK(source.setText(QStringLiteral("name\nalpha\nbeta\n")));
		TableRowsModel shown(&source);
		QObject receiver;
		const auto replaced = [&](const std::function<void()>& action) {
			bool called = false;
			QMetaObject::Connection connection;
			connection = QObject::connect(&shown, &TableRowsModel::matchesChanged, &receiver, [&] {
				QObject::disconnect(connection);
				called = true;
				action();
			});
			const auto found = shown.find(QStringLiteral("alpha"), true, 0, 0);
			QObject::disconnect(connection);
			CHECK(called && found.value(QStringLiteral("row")).toInt() == -1 &&
			      found.value(QStringLiteral("column")).toInt() == -1);
		};
		replaced([&] { shown.clearFind(); });
		CHECK(shown.matchCount() == 0 && shown.matchIndex() == 0 && shown.rowCount() == 2);
		replaced([&] { CHECK(source.setText(QStringLiteral("name\nreplacement\n"))); });
		CHECK(shown.matchCount() == 0 && shown.rowCount() == 1 &&
		      shown.cellText(0, 0) == QStringLiteral("replacement"));
		CHECK(source.setText(QStringLiteral("name\nalpha\nbeta\n")));
		replaced([&] { shown.setFilter(QStringLiteral("beta")); });
		CHECK(shown.matchCount() == 0 && shown.rowCount() == 1 &&
		      shown.cellText(0, 0) == QStringLiteral("beta"));
		shown.setFilter({});
		replaced([&] {
			const auto newer = shown.find(QStringLiteral("beta"), true, 0, 0);
			CHECK(newer.value(QStringLiteral("row")).toInt() == 1);
		});
		CHECK(shown.matchCount() == 1 && shown.matchIndex() == 1);
		const auto normal = shown.find(QStringLiteral("alpha"), true, 0, 0);
		CHECK(normal.value(QStringLiteral("row")).toInt() == 0 &&
		      normal.value(QStringLiteral("column")).toInt() == 0);
	}
	{
		FileTableModel source;
		CHECK(source.setText(QStringLiteral("name\nalpha\n")));
		QPointer<TableRowsModel> dying = new TableRowsModel(&source);
		QObject receiver;
		QObject::connect(dying, &TableRowsModel::matchesChanged, &receiver, [&] { delete dying.data(); });
		const auto found = dying->find(QStringLiteral("alpha"), true, 0, 0);
		CHECK(!dying && found.value(QStringLiteral("row")).toInt() == -1 &&
		      found.value(QStringLiteral("column")).toInt() == -1);
	}
	const auto column = [&](int c) {
		QStringList cells;
		for (int r = 0; r < rows.rowCount(); ++r)
			cells << rows.cellText(r, c);
		return cells.join(QLatin1Char('|'));
	};
	CHECK(rows.totalRows() == 4 && rows.shownRows() == 4 && rows.numeric(1) && !rows.numeric(0) &&
	      rows.heading(1) == QStringLiteral("value"));
	rows.sortBy(0);
	CHECK(rows.sortedColumn() == 0 && !rows.descending() && column(0) == QStringLiteral("a, b|item 1|item 2|item 10"));
	rows.sortBy(0);
	CHECK(rows.descending() && column(0) == QStringLiteral("item 10|item 2|item 1|a, b"));
	rows.sortBy(0);
	CHECK(rows.sortedColumn() == -1 && column(0) == QStringLiteral("item 10|item 2|item 1|a, b"));
	rows.sortBy(1);
	CHECK(column(1) == QStringLiteral("5|7|10|"));
	rows.sortBy(1);
	CHECK(column(1) == QStringLiteral("10|7|5|"));
	rows.sortBy(1);
	CHECK(rows.setFilter(QStringLiteral("ITEM 1")) == 2 && rows.shownRows() == 2 && rows.totalRows() == 4);
	CHECK(rows.setFilter(QString()) == 4);
	// Find: cells containing "1" - item 10, 10, item 1 - in shown order, wrapping.
	auto found = rows.find(QStringLiteral("1"), true, 0, 0);
	CHECK(found.value(QStringLiteral("row")).toInt() == 0 && found.value(QStringLiteral("column")).toInt() == 0 &&
	      rows.matchCount() == 3 && rows.matchIndex() == 1);
	const auto next = [&] {
		return rows.find(QStringLiteral("1"), true, found.value(QStringLiteral("row")).toInt(),
		                 found.value(QStringLiteral("column")).toInt());
	};
	found = next();
	CHECK(found.value(QStringLiteral("row")).toInt() == 1 && found.value(QStringLiteral("column")).toInt() == 1);
	found = next();
	CHECK(found.value(QStringLiteral("row")).toInt() == 2 && rows.matchIndex() == 3);
	CHECK(next().value(QStringLiteral("message")).toString() == QStringLiteral("Wrapped to the start"));
	CHECK(rows.find(QStringLiteral("zzz"), true, 0, 0).value(QStringLiteral("row")).toInt() == -1);
	// Copy: a row as TSV, everything shown as CSV with its quoting.
	CHECK(rows.rowText(0, QStringLiteral("tsv")) == QStringLiteral("item 10\t5"));
	CHECK(rows.shownText(QStringLiteral("csv")) == QStringLiteral("name,value\nitem 10,5\nitem 2,10\nitem 1,\n\"a, b\",7\n"));
	// Equal values keep the file's order, ascending and descending; by name, as the menu sorts.
	{
		FileTableModel ties;
		CHECK(ties.setText(QStringLiteral("k,v\na,1\nb,2\nc,1\n")));
		TableRowsModel tied(&ties);
		const auto keys = [&] {
			QStringList cells;
			for (int r = 0; r < tied.rowCount(); ++r)
				cells << tied.cellText(r, 0);
			return cells.join(QLatin1Char('|'));
		};
		tied.sortColumn(1, true);
		CHECK(keys() == QStringLiteral("b|a|c") && tied.descending() && tied.sortedColumn() == 1);
		tied.sortColumn(1, false);
		CHECK(keys() == QStringLiteral("a|c|b") && !tied.descending());
		tied.clearSort();
		CHECK(keys() == QStringLiteral("a|b|c") && tied.sortedColumn() == -1);
	}
	// Integers that share a double key keep exact S64/U64 numeric order.
	// Scientific notation mixed into that tie must not make a comparison cycle.
	{
		const QStringList expected{
		    QStringLiteral("-9223372036854775808"), QStringLiteral("-9223372036854775807"),
		    QStringLiteral("-9007199254740993"), QStringLiteral("-9007199254740992"),
		    QStringLiteral("-9.007199254740992e15"), QStringLiteral("0"),
		    QStringLiteral("9007199254740992"), QStringLiteral("9007199254740993"),
		    QStringLiteral("9223372036854775807"), QStringLiteral("9223372036854775808"),
		    QStringLiteral("18446744073709551614"), QStringLiteral("18446744073709551615")};
		auto input = expected;
		std::reverse(input.begin(), input.end());
		FileTableModel integers;
		TableRowsModel sorted(&integers);
		for (int permutation = 0; permutation < 3; ++permutation) {
			CHECK(integers.setText(QStringLiteral("value\n") + input.join(QLatin1Char('\n'))));
			CHECK(sorted.numeric(0));
			for (const bool descending : {false, true}) {
				sorted.sortColumn(0, descending);
				for (int row = 0; row < expected.size(); ++row)
					CHECK(sorted.cellText(row, 0) == expected[descending ? expected.size() - row - 1 : row]);
			}
			std::rotate(input.begin(), input.begin() + 3, input.end());
		}
	}
	// The columns shown in the user's order (CO-1c): the file's columns
	// stay as they are, the shown ones follow the order - cells, headings,
	// numbers, Copy - the sort stays on its file column and ends when that
	// column is hidden; a column outside the file or given twice changes
	// nothing; a new file shows every column again.
	{
		FileTableModel source;
		CHECK(source.setText(QStringLiteral("name,value,unit\nb,2,V\na,1,A\n")));
		TableRowsModel shown(&source);
		int fileChanges = 0;
		QObject::connect(&shown, &TableRowsModel::fileColumnsChanged, &shown, [&] { ++fileChanges; });
		const auto headings = [&] {
			QStringList out;
			for (int c = 0; c < shown.columnCount(); ++c)
				out << shown.heading(c);
			return out.join(QLatin1Char('|'));
		};
		CHECK(shown.fileColumns().size() == 3 &&
		      shown.fileColumns().at(1).toMap().value(QStringLiteral("numeric")).toBool() &&
		      shown.fileColumns().at(2).toMap().value(QStringLiteral("heading")).toString() == QStringLiteral("unit"));
		shown.sortColumn(1, true);
		CHECK(shown.cellText(0, 0) == QStringLiteral("b"));
		CHECK(shown.setColumnOrder({2, 1, 0}) && headings() == QStringLiteral("unit|value|name") &&
		      shown.numeric(1) && !shown.numeric(0) && shown.fileColumn(0) == 2 && shown.fileColumn(3) == -1);
		CHECK(shown.sortedColumn() == 1 && shown.descending() && shown.cellText(0, 2) == QStringLiteral("b") &&
		      shown.cellText(0, 0) == QStringLiteral("V"));
		CHECK(shown.rowText(0, QStringLiteral("csv")) == QStringLiteral("V,2,b"));
		CHECK(shown.find(QStringLiteral("A"), true, 0, 0).value(QStringLiteral("column")).toInt() == 0);
		// Value hidden: its sort ends; the filter reads the shown cells.
		CHECK(shown.setColumnOrder({0, 2}) && headings() == QStringLiteral("name|unit") && shown.sortedColumn() == -1);
		CHECK(shown.setFilter(QStringLiteral("2")) == 0 && shown.setFilter(QString()) == 2);
		CHECK(!shown.setColumnOrder({0, 0}) && !shown.setColumnOrder({3}) && !shown.setColumnOrder({QStringLiteral("x")}) &&
		      headings() == QStringLiteral("name|unit"));
		CHECK(shown.setColumnOrder({0, 1, 2}) && source.columnOrder().empty() && headings() == QStringLiteral("name|value|unit"));
		CHECK(fileChanges == 0);
		CHECK(shown.setColumnOrder({1}) && source.setText(QStringLiteral("x,y\n1,2\n")) && fileChanges == 1 &&
		      headings() == QStringLiteral("x|y"));
	}
	// The file read again keeps its sort and its filter - the filter field
	// shows what is applied; a sort past the new file's columns goes.
	rows.sortBy(1);
	rows.setFilter(QStringLiteral("item"));
	CHECK(table.setText(QStringLiteral("name,value\nitem 3,3\nother,9\nitem 1,1\n")) && rows.sortedColumn() == 1 &&
	      rows.filterText() == QStringLiteral("item") && rows.shownRows() == 2 && rows.cellText(0, 1) == QStringLiteral("1"));
	CHECK(table.setText(QStringLiteral("x\nitem\n")) && rows.sortedColumn() == -1 && rows.shownRows() == 1);
	rows.setFilter(QString());
	// NaN is no number: last, whichever way; digits of any script by value.
	{
		FileTableModel nan;
		CHECK(nan.setText(QStringLiteral("v\n3\nnan\n1\n2\n")));
		TableRowsModel byValue(&nan);
		byValue.sortColumn(0, false);
		CHECK(byValue.cellText(0, 0) == QStringLiteral("1") && byValue.cellText(2, 0) == QStringLiteral("3") &&
		      byValue.cellText(3, 0) == QStringLiteral("nan"));
		byValue.sortColumn(0, true);
		CHECK(byValue.cellText(0, 0) == QStringLiteral("3") && byValue.cellText(3, 0) == QStringLiteral("nan"));
		FileTableModel arabic;
		CHECK(arabic.setText(QString::fromUtf8("k\nx \xD9\xA5\nx 9\nx 10\n")));
		TableRowsModel byName(&arabic);
		byName.sortColumn(0, false);
		CHECK(byName.cellText(0, 0) == QString::fromUtf8("x \xD9\xA5") && byName.cellText(2, 0) == QStringLiteral("x 10"));
	}
	// A CSV of about 10 MB: read, sorted, filtered and searched, timed.
	{
		QString csv = QStringLiteral("time_ms,level,event,value\n");
		csv.reserve(10 * 1024 * 1024);
		int warns = 0;
		for (int i = 0; csv.size() < 10 * 1024 * 1024; ++i, warns += i % 5 == 4 ? 1 : 0)
			csv += QStringLiteral("%1,%2,%3,%4\n").arg(i * 250).arg(i % 5 == 3 ? QStringLiteral("WARN") : QStringLiteral("INFO"))
			           .arg(i % 5 == 3 ? QStringLiteral("threshold") : QStringLiteral("sample")).arg(220 + (i * 37) % 23);
		FileTableModel big;
		TableRowsModel bigRows(&big);
		QElapsedTimer clock;
		clock.start();
		CHECK(big.setText(csv));
		const auto readMs = clock.restart();
		bigRows.sortColumn(3, true);
		const auto sortMs = clock.restart();
		const auto shown = bigRows.setFilter(QStringLiteral("WARN"));
		const auto filterMs = clock.restart();
		const auto first = bigRows.find(QStringLiteral("threshold"), true, 0, 0);
		const auto findMs = clock.elapsed();
		std::printf("A CSV of %lld bytes, %d rows: read in %lld ms, sorted in %lld ms, filtered in %lld ms, "
		            "searched in %lld ms\n",
		            static_cast<long long>(csv.size()), big.rowCount(), static_cast<long long>(readMs),
		            static_cast<long long>(sortMs), static_cast<long long>(filterMs), static_cast<long long>(findMs));
		CHECK(shown == warns && first.value(QStringLiteral("row")).toInt() == 0 &&
		      bigRows.matchCount() == shown);
	}
}

// The descriptor codec, on the bytes of this test's own model: offered first
// for /telemetry/descriptor.bin and for a renamed copy (by its "TDS3"), its
// fingerprint, the header's fields and sections as regions, the endpoint tree,
// Find, and Copy as text, JSON and TSV. Something else under the descriptor's
// name says why and stays hex; a surer codec is tried before an earlier one.
void descriptorCodec(const QString& folder)
{
	using telemetry::ux::DescriptorContent;
	using telemetry::ux::FileCodec;
	using telemetry::ux::FileCodecContext;
	using telemetry::ux::FileIdentity;
	using telemetry::ux::FileMatch;
	const auto write = [&](const char* name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + QLatin1String(name);
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	const QByteArray bytes(reinterpret_cast<const char*>(packed.data()), static_cast<qsizetype>(packed.size()));
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	// Before any byte: the codec that takes a device path by its place and
	// name, the one the file list names its files by.
	CHECK(open.codecForPath(QStringLiteral("/telemetry/descriptor.bin")) == QStringLiteral("Descriptor") &&
	      open.codecForPath(QStringLiteral("/telemetry/values.bin")) == QStringLiteral("Values") &&
	      open.codecForPath(QStringLiteral("/cfg/limits.json")) == QStringLiteral("JSON") &&
	      open.codecForPath(QStringLiteral("/logs/large.bin")).isEmpty());
	const auto local = write("descriptor.bin", bytes);
	open.open(local, QStringLiteral("/telemetry/descriptor.bin"));
	auto* content = open.contentFor(local);
	CHECK(content && content->codecName() == QStringLiteral("Descriptor") && content->format() == QStringLiteral("Descriptor"));
	auto* decoded = qobject_cast<DescriptorContent*>(content->decoded());
	CHECK(decoded && decoded->valid() && decoded->fieldCount() == 1);
	CHECK(decoded->fingerprint() ==
	      QStringLiteral("0x") + QStringLiteral("%1").arg(descriptor.fingerprint(), 16, 16, QLatin1Char('0')).toUpper());
	CHECK(decoded->fingerprintGroups().split(QLatin1Char(' ')).size() == 4);
	CHECK(content->codecView().toString().endsWith(QStringLiteral("DescriptorView.qml")));

	// The header's 17 fields under "header", and its sections.
	const auto regions = content->regions();
	int fields = 0;
	QStringList names;
	for (const auto& entry : regions) {
		const auto region = entry.toMap();
		names << region.value(QStringLiteral("name")).toString();
		if (region.value(QStringLiteral("depth")).toInt() == 1)
			++fields;
	}
	CHECK(fields == 17 && names.contains(QStringLiteral("fingerprint")) && names.contains(QStringLiteral("endpoints")));
	CHECK(regions.front().toMap().value(QStringLiteral("length")).toInt() == 64);

	// The tree as the Device tree draws it (DV-1): test › Value, no family level
	// above the groups, its path in the one grammar, its kind for the icon.
	using Tree = telemetry::ux::DescriptorTreeModel;
	auto* model = decoded->endpoints();
	CHECK(model->rowCount() == 1);
	const auto group = model->index(0, 0);
	const auto value = model->index(0, 0, group);
	CHECK(model->data(group).toString() == QStringLiteral("test") && model->data(value).toString() == QStringLiteral("Value"));
	CHECK(model->data(group, Tree::KindRole).toString() == QStringLiteral("group") &&
	      model->data(group, Tree::ShownKindRole).toString() == QStringLiteral("group") &&
	      model->data(group, Tree::CountTextRole).toString() == QStringLiteral("1 Field") &&
	      model->data(value, Tree::ShownKindRole).toString() == QStringLiteral("value"));
	CHECK(decoded->pathOf(value) == QStringLiteral("test/Value"));
	// A row copied whole, a cell for each column: nothing declared, then its ID.
	const auto id = model->data(value, Tree::IdTextRole).toString();
	CHECK(id.count(QLatin1Char(':')) == 1 && model->data(group, Tree::IdTextRole).toString().isEmpty());
	CHECK(decoded->rowOf(value) == QStringLiteral("Value\tu32\tread\t\t\t\t\t") + id);
	CHECK(decoded->textOfAll(QStringLiteral("tsv")).contains(QStringLiteral("test/Value\tendpoint\tu32\tread")));
	// An endpoint's JSON: its type and access by name, members (none here) apart.
	CHECK(decoded->textOf(value, QStringLiteral("json")).contains(QStringLiteral("\"access\": \"read\"")));
	CHECK(decoded->textOf(value, QStringLiteral("json")).contains(QStringLiteral("\"Value\"")) &&
	      decoded->textOf(value, QStringLiteral("json")).contains(QStringLiteral("\"u32\"")));
	CHECK(decoded->textOf(group, QStringLiteral("text")) == QStringLiteral("test\n  Value: u32 (read)\n"));

	// Find keeps the matches and their parents; nothing matching leaves nothing.
	// The tree under it is never rebuilt: a kept index follows its row through
	// a find that keeps it, and is gone - naming nothing - once it is hidden.
	const QPersistentModelIndex kept(value);
	CHECK(decoded->setFilter(QStringLiteral("val")) == 1 && model->rowCount() == 1);
	CHECK(kept.isValid() && decoded->pathOf(kept) == QStringLiteral("test/Value") &&
	      decoded->matches(kept) && !decoded->matches(model->index(0, 0)));
	CHECK(decoded->setFilter(QStringLiteral("nothing here")) == 0 && model->rowCount() == 0);
	CHECK(!kept.isValid() && decoded->textOf(kept, QStringLiteral("text")).isEmpty() &&
	      decoded->pathOf(kept).isEmpty() && decoded->textOfAll(QStringLiteral("text")).isEmpty());
	CHECK(decoded->setFilter(QString()) == 0 && model->rowCount() == 1);
	// A match inside a match counts once: the group, not also its endpoint.
	CHECK(decoded->setFilter(QStringLiteral("test")) == 1);
	CHECK(decoded->setFilter(QString()) == 0);
	// An index of another model names nothing here.
	CHECK(decoded->textOf(open.index(0, 0), QStringLiteral("text")).isEmpty() &&
	      decoded->rowOf(open.index(0, 0)).isEmpty());

	// A renamed copy is still a descriptor, by its signature.
	const auto renamed = write("copy.dat", bytes);
	open.open(renamed);
	CHECK(open.contentFor(renamed)->codecName() == QStringLiteral("Descriptor"));

	// Something else under its name: why not, and the file stays hex.
	const auto other = write("not-a-descriptor.bin", QByteArray(80, '\x07'));
	open.open(other, QStringLiteral("/telemetry/descriptor.bin"));
	auto* broken = open.contentFor(other);
	CHECK(broken && !broken->decoded() &&
	      broken->codecProblem() == QStringLiteral("This descriptor cannot be read: its bytes are not laid out as a "
	                                             "descriptor (at byte 0). It is shown as Hex.") &&
	      broken->format() == QStringLiteral("Binary"));

	// The surer match first: a later codec that knows the signature beats an
	// earlier one that only knows the name.
	telemetry::ux::OpenFiles ranked;
	int byName = 0, bySignature = 0;
	ranked.addCodec(FileCodec{QStringLiteral("ByName"),
	                          [](const FileIdentity& identity) {
		                          return identity.devicePath.endsWith(QStringLiteral(".x")) ? FileMatch::Path : FileMatch::No;
	                          },
	                          [&](const QByteArray&, const FileCodecContext&, QString&) -> std::unique_ptr<QObject> {
		                          ++byName;
		                          return std::make_unique<QObject>();
	                          },
	                          {}});
	ranked.addCodec(FileCodec{QStringLiteral("BySignature"),
	                          [](const FileIdentity& identity) {
		                          return identity.head.startsWith("SIG") ? FileMatch::Signature : FileMatch::No;
	                          },
	                          [&](const QByteArray&, const FileCodecContext&, QString&) -> std::unique_ptr<QObject> {
		                          ++bySignature;
		                          return std::make_unique<QObject>();
	                          },
	                          {}});
	const auto both = write("both.x", "SIG and a name");
	ranked.open(both, QStringLiteral("/data/both.x"));
	CHECK(ranked.contentFor(both)->codecName() == QStringLiteral("BySignature") && bySignature == 1 && byName == 0);
}

// What a descriptor says of a value beyond its type (DV-2): the unit, range,
// step and default of a Field and of a type's members, an enum's values with
// their codes, an endpoint's ID; a Service's request and its reply apart, the
// reply's members with what their type declares. A copy says the same, whether
// the rows were opened or not.
void descriptorFacts()
{
	using telemetry::ux::DescriptorContent;
	using Tree = telemetry::ux::DescriptorTreeModel;
	DescriptorContent content(bytesOf(declaredPacked));
	CHECK(content.valid() && content.fieldCount() == 2 && content.commandCount() == 1 && content.serviceCount() == 2);
	auto* model = content.endpoints();
	const QStringList formats{QStringLiteral("text"), QStringLiteral("json"), QStringLiteral("tsv")};
	QStringList unopened;
	for (const auto& format : formats)
		unopened << content.textOfAll(format);

	const auto child = [&](const QModelIndex& parent, const char* name) {
		if (model->canFetchMore(parent))
			model->fetchMore(parent);
		for (int row = 0; row < model->rowCount(parent); ++row)
			if (const auto index = model->index(row, 0, parent); model->data(index).toString() == QLatin1String(name))
				return index;
		return QModelIndex{};
	};
	const auto said = [&](const QModelIndex& index) {
		CHECK(index.isValid());
		QStringList cells;
		for (const int role : {int(Tree::UnitRole), int(Tree::RangeRole), int(Tree::StepRole), int(Tree::DefaultRole)})
			cells << model->data(index, role).toString();
		return cells.join(QLatin1Char('|'));
	};
	const auto group = child({}, "facts");
	const auto volts = child(group, "Volts");
	CHECK(said(group) == QStringLiteral("|||"));
	CHECK(said(volts) == QStringLiteral("V|0 to 300|0.5|230"));
	CHECK(model->data(volts, Tree::FactsRole).toString() == QStringLiteral("range 0 to 300 V · step 0.5 · default 230"));

	const auto setup = child(group, "Setup");
	CHECK(said(setup) == QStringLiteral("|||") && said(child(setup, "rateHz")) == QStringLiteral("Hz|100 to 10000||1000"));
	// Below an array a row stands for every element: no one default is theirs.
	const auto channels = child(setup, "channels");
	CHECK(content.pathOf(child(channels, "gain")) == QStringLiteral("facts/Setup.channels.gain"));
	CHECK(said(child(channels, "gain")) == QStringLiteral("V/V|0 to 10|0.25|"));
	CHECK(said(child(channels, "mode")) == QStringLiteral("|Idle (0), Run (1)||"));
	CHECK(model->data(child(channels, "mode"), Tree::FactsRole).toString() == QStringLiteral("values Idle (0), Run (1)"));

	// A Command's arguments below it, with their defaults.
	const auto apply = child(group, "Apply");
	CHECK(said(child(apply, "gain")) == QStringLiteral("V/V|0 to 10|0.25|1"));
	CHECK(said(child(apply, "mode")) == QStringLiteral("|Idle (0), Run (1)||Run (1)"));

	// A Service's request and its reply, each under its own row; one that asks
	// for nothing has its reply alone.
	const auto measure = child(group, "Measure");
	CHECK(model->rowCount(measure) == 2 && !model->canFetchMore(measure));
	const auto request = child(measure, "Request"), response = child(measure, "Response");
	CHECK(model->data(request, Tree::KindRole).toString() == QStringLiteral("request") &&
	      model->data(response, Tree::KindRole).toString() == QStringLiteral("response") &&
	      model->data(response, Tree::TypeRole).toString().endsWith(QStringLiteral("Reading")));
	CHECK(content.pathOf(request) == QStringLiteral("facts/Measure") &&
	      content.pathOf(child(request, "gain")) == QStringLiteral("facts/Measure.gain") &&
	      content.pathOf(child(response, "voltage")) == QStringLiteral("facts/Measure -> voltage"));
	CHECK(said(child(request, "gain")) == QStringLiteral("V/V|0 to 10|0.25|1"));
	CHECK(said(child(response, "voltage")) == QStringLiteral("V|0 to 300||"));
	// Of a reply the unit and the range: nobody enters its values.
	const auto used = child(response, "used");
	CHECK(content.pathOf(child(used, "gain")) == QStringLiteral("facts/Measure -> used.gain") &&
	      said(child(used, "gain")) == QStringLiteral("V/V|0 to 10||"));
	const auto latest = child(group, "Latest");
	CHECK(model->rowCount(latest) == 1 && !child(latest, "Request").isValid() && child(latest, "Response").isValid());

	// The ID in its two forms, of an endpoint only.
	const auto idText = model->data(measure, Tree::IdTextRole).toString();
	const auto wire = model->data(measure, Tree::IdWireRole).toString().mid(2).toUInt(nullptr, 16);
	CHECK(idText == QStringLiteral("%1:%2").arg(wire >> 16).arg(wire & 0xffffu));
	CHECK(model->data(request, Tree::IdTextRole).toString().isEmpty() &&
	      model->data(child(apply, "gain"), Tree::IdWireRole).toString().isEmpty());

	// A copy says the same of rows opened and rows never opened.
	for (qsizetype i = 0; i < formats.size(); ++i)
		CHECK(content.textOfAll(formats[i]) == unopened[i]);
	CHECK(unopened[0].contains(QStringLiteral("  Volts: f32 (read, write) · range 0 to 300 V · step 0.5 · default 230\n")) &&
	      unopened[0].contains(QStringLiteral("voltage: f32 · range 0 to 300 V\n")));
	CHECK(unopened[1].contains(QStringLiteral("\"default\": \"230\"")) &&
	      unopened[1].contains(QStringLiteral("\"range\": \"Idle (0), Run (1)\"")) &&
	      unopened[1].contains(QStringLiteral("\"id\": \"%1\"").arg(idText)));
	const auto lines = unopened[2].split(QLatin1Char('\n'), Qt::SkipEmptyParts);
	CHECK(lines.front() == QStringLiteral("path\tkind\ttype\taccess\ttypeName\tunit\trange\tstep\tdefault\tid"));
	for (const auto& line : lines)
		CHECK(line.count(QLatin1Char('\t')) == 9);
	CHECK(unopened[2].contains(QStringLiteral("facts/Measure -> voltage\tmember\tf32\t\t\tV\t0 to 300\t\t\t\n")));

	// Find reaches a reply's member and opens the way to it.
	DescriptorContent fresh(bytesOf(declaredPacked));
	CHECK(fresh.setFilter(QStringLiteral("voltage")) == 2 && fresh.setFilter(QStringLiteral("measure -> volt")) == 1);
	auto* found = fresh.endpoints();
	auto at = found->index(0, 0, found->index(0, 0));
	CHECK(found->data(at).toString() == QStringLiteral("Measure") && found->rowCount(at) == 1);
	at = found->index(0, 0, at);
	CHECK(found->data(at).toString() == QStringLiteral("Response") &&
	      fresh.pathOf(found->index(0, 0, at)) == QStringLiteral("facts/Measure -> voltage"));
}

namespace {
// The values file as a host reads it: whole, in pieces.
QByteArray valuesBytes()
{
	QByteArray bytes;
	std::array<std::byte, 64> piece{};
	resource::Cursor cursor = 0;
	for (int guard = 0; guard < 100; ++guard) {
		const auto result = valuesFile.read(cursor, piece);
		CHECK(result.status == resource::Status::Ok);
		bytes.append(reinterpret_cast<const char*>(piece.data()), static_cast<qsizetype>(result.written));
		cursor = result.next;
		if (result.eof)
			return bytes;
	}
	CHECK(false);
	return bytes;
}

QByteArray descriptorBytes()
{
	return QByteArray(reinterpret_cast<const char*>(packed.data()), static_cast<qsizetype>(packed.size()));
}

// The first Field's shown row: group "test", Field "Value".
QModelIndex valueRow(QAbstractItemModel& fields)
{
	return fields.index(0, 0, fields.index(0, 0));
}
} // namespace

// The values codec: values.bin read against the descriptor it names - the one
// beside it, the context's, or one chosen by hand, only with its fingerprint -
// its tree with values, the regions of every token, a newer snapshot marking
// what changed, Hold, Find and Copy; a broken file says why and stays hex.
void valuesCodec(const QString& folder)
{
	using telemetry::ux::FileCodecContext;
	using telemetry::ux::ValuesContent;
	using telemetry::ux::ValuesTreeModel;
	const auto write = [&](const QString& name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + name;
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	device.value = 42;
	const auto bytes = valuesBytes();
	CHECK(bytes.startsWith("TVL3") && bytes.size() == 24 + 1 + 4);

	// Beside its descriptor, as a device's folder keeps them.
	write(QStringLiteral("device-a/telemetry/descriptor.bin"), descriptorBytes());
	const auto local = write(QStringLiteral("device-a/telemetry/values.bin"), bytes);
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	open.open(local, QStringLiteral("/telemetry/values.bin"));
	auto* content = open.contentFor(local);
	CHECK(content && content->codecName() == QStringLiteral("Values") && content->format() == QStringLiteral("Values"));
	CHECK(content->codecView().toString().endsWith(QStringLiteral("ValuesView.qml")));
	auto* values = qobject_cast<ValuesContent*>(content->decoded());
	CHECK(values && values->valid() && !values->needsDescriptor() && values->problem().isEmpty());
	CHECK(values->fingerprint() == descriptor.fingerprint() && values->fingerprintGroups().split(QLatin1Char(' ')).size() == 4);
	CHECK(values->summary() == QStringLiteral("1 Field in 1 group") && values->snapshots() == 1);
	// The header's six fields, and the Field's token with its status and value.
	QStringList paths;
	for (const auto& entry : values->regions())
		paths << entry.toMap().value(QStringLiteral("path")).toString();
	CHECK(paths.contains(QStringLiteral("header › fingerprint")) && paths.contains(QStringLiteral("test/Value")) &&
	      paths.contains(QStringLiteral("test/Value › status")) && paths.contains(QStringLiteral("test/Value › value")));

	auto* fields = values->fields();
	CHECK(fields->rowCount() == 1 && fields->data(fields->index(0, 0)).toString() == QStringLiteral("test"));
	const QPersistentModelIndex row(valueRow(*fields));
	CHECK(fields->data(row, ValuesTreeModel::ValueRole).toString() == QStringLiteral("42") &&
	      fields->data(row, ValuesTreeModel::TypeRole).toString() == QStringLiteral("u32") &&
	      !fields->data(row, ValuesTreeModel::ChangedRole).toBool());
	CHECK(values->pathOf(row) == QStringLiteral("test/Value") && values->valueOf(row) == QStringLiteral("42") &&
	      values->rowOf(row) == QStringLiteral("Value\t42\tu32"));
	CHECK(values->textOf(row, QStringLiteral("text")) == QStringLiteral("Value = 42\n"));
	CHECK(values->textOfAll(QStringLiteral("tsv")) == QStringLiteral("path\tvalue\ttype\ntest/Value\t42\tu32\n"));
	CHECK(values->textOfAll(QStringLiteral("json")).contains(QStringLiteral("\"Value\": 42")));
	CHECK(values->valueOf(fields->index(0, 0)).isEmpty() && values->textOf(QModelIndex(), QStringLiteral("text")).isEmpty());

	// A newer snapshot: the value in place, marked as changed; the same again unmarks it.
	device.value = 43;
	CHECK(values->update(valuesBytes()).isEmpty());
	CHECK(row.isValid() && fields->data(row, ValuesTreeModel::ValueRole).toString() == QStringLiteral("43") &&
	      fields->data(row, ValuesTreeModel::ChangedRole).toBool() && values->changedCount() == 1 &&
	      values->snapshots() == 2);
	CHECK(values->update(valuesBytes()).isEmpty());
	CHECK(!fields->data(row, ValuesTreeModel::ChangedRole).toBool() && values->changedCount() == 0);
	// Held: newer snapshots wait and the shown values stay; released, the newest shows.
	values->setHeld(true);
	device.value = 44;
	CHECK(values->update(valuesBytes()).isEmpty());
	device.value = 45;
	CHECK(values->update(valuesBytes()).isEmpty());
	CHECK(values->waiting() == 2 && fields->data(row, ValuesTreeModel::ValueRole).toString() == QStringLiteral("43"));
	values->setHeld(false);
	CHECK(values->waiting() == 0 && fields->data(row, ValuesTreeModel::ValueRole).toString() == QStringLiteral("45") &&
	      fields->data(row, ValuesTreeModel::ChangedRole).toBool());
	// Something that is not a snapshot of it: refused, the values stay.
	auto broken = valuesBytes();
	broken[24] = 7;
	CHECK(!values->update(broken).isEmpty() && fields->data(row, ValuesTreeModel::ValueRole).toString() == QStringLiteral("45"));
	CHECK(!values->update(descriptorBytes()).isEmpty());
	// Find: the Field by name; nothing matching shows nothing; the row comes back.
	CHECK(values->setFilter(QStringLiteral("val")) == 1 && fields->rowCount() == 1 && row.isValid() &&
	      values->matches(row));
	CHECK(values->setFilter(QStringLiteral("nothing here")) == 0 && fields->rowCount() == 0 && !row.isValid() &&
	      values->textOfAll(QStringLiteral("text")).isEmpty());
	CHECK(values->setFilter(QString()) == 0 && fields->rowCount() == 1);
	CHECK(values->textOf(open.index(0, 0), QStringLiteral("text")).isEmpty());

	// Alone, with no descriptor at hand: it waits for one and says which.
	device.value = 42;
	const auto alone = write(QStringLiteral("loose/values.bin"), bytes);
	open.open(alone);
	auto* waiting = qobject_cast<ValuesContent*>(open.contentFor(alone)->decoded());
	CHECK(waiting && !waiting->valid() && waiting->needsDescriptor() && waiting->fingerprint() == descriptor.fingerprint());
	CHECK(waiting->fields()->rowCount() == 0 && waiting->textOfAll(QStringLiteral("text")).isEmpty());
	// Only a descriptor with its fingerprint is taken.
	static constexpr telemetry::Model otherModel{
	    telemetry::group("test", telemetry::field<&Device::read>("Other", device))};
	static constexpr telemetry::descriptor::Descriptor otherDescriptor{otherModel};
	static constexpr auto otherPacked = telemetry::descriptor::packDescriptor<otherDescriptor>();
	const auto other = write(QStringLiteral("loose/other.bin"),
	                         QByteArray(reinterpret_cast<const char*>(otherPacked.data()), static_cast<qsizetype>(otherPacked.size())));
	CHECK(waiting->useDescriptor(QUrl::fromLocalFile(other)).contains(QStringLiteral("fingerprint")) &&
	      !waiting->valid() && waiting->needsDescriptor());
	CHECK(!waiting->useDescriptor(QUrl::fromLocalFile(folder + QStringLiteral("/loose/missing.bin"))).isEmpty());
	const auto chosen = write(QStringLiteral("loose/descriptor-copy.bin"), descriptorBytes());
	CHECK(waiting->useDescriptor(QUrl::fromLocalFile(chosen)).isEmpty() && waiting->valid() &&
	      !waiting->needsDescriptor() && waiting->fields()->rowCount() == 1 &&
	      waiting->valueOf(valueRow(*waiting->fields())) == QStringLiteral("42"));

	// The context's descriptor: none at first, then a device is admitted.
	bool known = false;
	telemetry::ux::OpenFiles later;
	telemetry::ux::installTelemetryCodecs(later);
	FileCodecContext context;
	context.descriptor = [&known](quint64 fingerprint) {
		return known && fingerprint == descriptor.fingerprint() ? descriptorBytes() : QByteArray{};
	};
	later.setContext(context);
	later.open(alone);
	CHECK(qobject_cast<ValuesContent*>(later.contentFor(alone)->decoded())->needsDescriptor());
	known = true;
	later.contextChanged();
	auto* found = qobject_cast<ValuesContent*>(later.contentFor(alone)->decoded());
	CHECK(found && found->valid() && found->valueOf(valueRow(*found->fields())) == QStringLiteral("42"));

	// Not a values file under its name: why, and the file stays hex.
	auto wrongVersion = bytes;
	wrongVersion[4] = 9;
	const auto wrong = write(QStringLiteral("loose/values-wrong.bin"), wrongVersion);
	open.open(wrong, QStringLiteral("/telemetry/values.bin"));
	auto* refused = open.contentFor(wrong);
	CHECK(refused && !refused->decoded() && refused->codecProblem().startsWith(QStringLiteral("Not a valid Values file:")) &&
	      refused->format() == QStringLiteral("Binary"));
}

// A descriptor that cannot be read says why in the files-only card's words,
// never a status number (FL-1b): empty, too large, another version, ending
// early at a byte, a fingerprint that does not match its content, or bytes
// not laid out as a descriptor at the byte where that shows. In the viewer a
// changed copy is said to be one; values.bin beside a broken descriptor is
// read with the context's descriptor of its fingerprint, and says why when
// there is none.
void descriptorWords(const QString& folder)
{
	using telemetry::ux::DescriptorContent;
	using telemetry::ux::FileCodecContext;
	using telemetry::ux::ValuesContent;
	using Kind = DescriptorContent::Problem::Kind;
	const auto write = [&](const QString& name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + name;
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	const auto good = descriptorBytes();
	const auto words = [](const QByteArray& bytes) { return DescriptorContent::phrase(DescriptorContent::check(bytes)); };
	CHECK(DescriptorContent::check(good).kind == Kind::None && words(good).isEmpty());
	CHECK(words({}) == QStringLiteral("it is empty"));
	CHECK(words(QByteArray(4194305, 'T')) ==
	      QStringLiteral("it is 4194305 bytes, more than the 4194304 bytes this program accepts"));
	auto version = good;
	version[4] = 4;
	CHECK(words(version) == QStringLiteral("it is version 4; this program reads version 3"));
	CHECK(words(good.left(40)) == QStringLiteral("it ends early, at byte 40"));
	CHECK(words(good.left(good.size() - 1)) == QStringLiteral("it ends early, at byte %1").arg(good.size() - 1));
	CHECK(words(QByteArray("TD")) == QStringLiteral("it ends early, at byte 2"));
	auto changed = good;
	changed[changed.size() - 1] = static_cast<char>(changed[changed.size() - 1] ^ 0x5A);
	CHECK(DescriptorContent::check(changed).kind == Kind::Fingerprint &&
	      words(changed) == QStringLiteral("its fingerprint does not match its content"));
	CHECK(words(QByteArray(80, 'X')) == QStringLiteral("its bytes are not laid out as a descriptor (at byte 0)"));
	auto header = good;
	header[8] = 32;
	CHECK(words(header) == QStringLiteral("its bytes are not laid out as a descriptor (at byte 8)"));
	// Descriptor v3.1 only: every device's says minor 1 and the group tree's
	// flag, and reads. A v3.0 descriptor (minor 0) is refused in the SDK's
	// words; a minor past 1, and a header flag other than the group tree's,
	// are not read.
	const auto named = bytesOf(richPacked);
	CHECK(good[6] == 1 && good[10] == 1 && named[6] == 1 && named[7] == 0 &&
	      DescriptorContent::check(named).kind == Kind::None);
	auto older = good;
	older[6] = 0;
	CHECK(DescriptorContent::check(older).kind == Kind::OldMinor && DescriptorContent::check(older).at == 6);
	CHECK(words(older) == QStringLiteral("Descriptor v3.0 is not supported: this SDK reads descriptor v3.1 only"));
	DescriptorContent fromOlder(older);
	CHECK(!fromOlder.valid() && fromOlder.problem() == words(older));
	auto minor = named;
	minor[6] = 2;
	CHECK(words(minor) == QStringLiteral("its bytes are not laid out as a descriptor (at byte 6)"));
	auto flags = named;
	flags[10] = 2;
	CHECK(words(flags) == QStringLiteral("its bytes are not laid out as a descriptor (at byte 10)"));
	CHECK(words(good + QByteArray(1, '\0')) ==
	      QStringLiteral("its bytes are not laid out as a descriptor (at byte %1)").arg(good.size()));
	// A record past the header that does not read, the fingerprint made to match.
	auto record = good;
	record[64] = static_cast<char>(0x7F);
	quint64 hash = telemetry::descriptor::fingerprintBasis;
	for (qsizetype i = 0; i < record.size(); ++i) {
		hash ^= i >= 16 && i < 24 ? 0 : static_cast<quint8>(record[i]);
		hash *= telemetry::descriptor::fingerprintPrime;
	}
	for (int i = 0; i < 8; ++i)
		record[16 + i] = static_cast<char>((hash >> (8 * i)) & 0xFF);
	CHECK(words(record) == QStringLiteral("its bytes are not laid out as a descriptor"));
	// The content's own error is the same phrase.
	DescriptorContent fromChanged(changed);
	CHECK(!fromChanged.valid() && fromChanged.problem() == QStringLiteral("its fingerprint does not match its content"));

	// In the viewer: the sentence for a copy changed after it was built.
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	const auto changedCopy = write(QStringLiteral("words/telemetry/descriptor.bin"), changed);
	open.open(changedCopy, QStringLiteral("/telemetry/descriptor.bin"));
	auto* shown = open.contentFor(changedCopy);
	CHECK(shown && !shown->decoded() && shown->format() == QStringLiteral("Binary") &&
	      shown->codecProblem() == QStringLiteral("This descriptor cannot be read: its fingerprint does not match its "
	                                            "content, so it was changed after it was built. It is shown as Hex."));
	const auto emptyCopy = write(QStringLiteral("words/empty/descriptor.bin"), {});
	open.open(emptyCopy, QStringLiteral("/telemetry/descriptor.bin"));
	CHECK(open.contentFor(emptyCopy)->codecProblem() ==
	      QStringLiteral("This descriptor cannot be read: it is empty. It is shown as Text."));

	// values.bin beside the changed descriptor: its header names the right
	// fingerprint, its bytes do not read. Without another, the view says so.
	device.value = 42;
	const auto values = write(QStringLiteral("words/telemetry/values.bin"), valuesBytes());
	open.open(values, QStringLiteral("/telemetry/values.bin"));
	auto* waiting = qobject_cast<ValuesContent*>(open.contentFor(values)->decoded());
	CHECK(waiting && !waiting->valid() && waiting->needsDescriptor() &&
	      waiting->besideProblem() ==
	          QStringLiteral("values.bin cannot be decoded: telemetry/descriptor.bin beside it cannot be read."));
	// The connected device's descriptor of its fingerprint reads it: a broken
	// neighbour never blocks decoding.
	telemetry::ux::OpenFiles connected;
	telemetry::ux::installTelemetryCodecs(connected);
	FileCodecContext context;
	int asked = 0;
	context.descriptor = [&](quint64 fingerprint) {
		++asked;
		return fingerprint == descriptor.fingerprint() ? descriptorBytes() : QByteArray{};
	};
	connected.setContext(context);
	connected.open(values, QStringLiteral("/telemetry/values.bin"));
	auto* read = qobject_cast<ValuesContent*>(connected.contentFor(values)->decoded());
	CHECK(asked == 1 && read && read->valid() && read->besideProblem().isEmpty() &&
	      read->valueOf(valueRow(*read->fields())) == QStringLiteral("42"));
	// A good descriptor beside it is still taken first, the context not asked.
	write(QStringLiteral("words/telemetry/descriptor.bin"), good);
	connected.open(values, QStringLiteral("/telemetry/values.bin"));
	CHECK(asked == 1 && qobject_cast<ValuesContent*>(connected.contentFor(values)->decoded())->valid());
}

// What a project's copy is against the device's bytes as read (FL-1d): the
// same, a byte saved differently, a length changed, no record, no copy.
// FL-1e: what a copy's state line says - when the device's bytes were read,
// when the copy was saved, how many of its saved bytes are not the device's -
// and a save heard by OpenFiles; the comparison the trees mark a copy with;
// the device's path a copy's record names; the descriptor fingerprints the
// FL-1f banner compares.
void copyFacts(const QString& folder)
{
	using telemetry::ux::DeviceBytes;
	using telemetry::ux::FileCodecContext;
	using telemetry::ux::FileContent;
	using telemetry::ux::OpenFiles;
	const auto device = folder + QStringLiteral("/facts/Bench [EMU-2]");
	const auto local = device + QStringLiteral("/config/gain.bin");
	const auto path = QStringLiteral("/config/gain.bin");
	CHECK(QDir().mkpath(QFileInfo(local).absolutePath()));
	const auto put = [](const QString& file, const QByteArray& bytes) {
		QFile out(file);
		const bool written = out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(bytes) == bytes.size();
		DeviceBytes::changed();
		return written;
	};
	CHECK(put(local, QByteArray("ABCDEFGH")));
	const auto readAt = QDateTime::currentDateTime().addSecs(-120);
	CHECK(DeviceBytes::keep(device, local, path, readAt).isEmpty());
	CHECK(DeviceBytes::devicePathOf(local) == path && DeviceFileTransfers::devicePathOf(local) == path &&
	      DeviceBytes::devicePathOf(device + QStringLiteral("/config/none.bin")).isEmpty());
	auto copy = DeviceBytes::compare(local);
	CHECK(copy.exists && copy.known && copy.differs == 0 && !copy.written && copy.readAt.secsTo(readAt) == 0 &&
	      copy.savedAt == QFileInfo(local).lastModified());
	// Asked again with nothing changed: the same answer.
	const auto again = DeviceBytes::compare(local);
	CHECK(again.known && again.differs == 0 && again.readAt == copy.readAt);
	CHECK(!DeviceBytes::compare(local, QStringLiteral("/config/other.bin")).known);
	CHECK(put(local, QByteArray("AxCDEFGHij")));
	copy = DeviceBytes::compare(local);
	CHECK(copy.known && copy.differs == 1 + 2);
	// A record kept anew, as after a write read back: compared again.
	CHECK(DeviceBytes::keepBytes(device, local, path, QByteArray("AxCDEFGHij"), QDateTime::currentDateTime(), true)
	          .isEmpty());
	copy = DeviceBytes::compare(local);
	CHECK(copy.known && copy.differs == 0 && copy.written);
	DeviceBytes::forget(local);
	copy = DeviceBytes::compare(local);
	CHECK(copy.exists && !copy.known && copy.differs == 0 && !copy.readAt.isValid());
	CHECK(!DeviceBytes::compare(device + QStringLiteral("/config/none.bin")).exists);

	// The facts of a FileContent, through OpenFiles as a host has them.
	CHECK(put(local, QByteArray("ABCDEFGH")));
	CHECK(DeviceBytes::keep(device, local, path, readAt).isEmpty());
	OpenFiles open;
	open.setReferenceLookup(DeviceBytes::lookup());
	QStringList saved;
	QObject::connect(&open, &OpenFiles::fileSaved, &open, [&](const QString& file) { saved << file; });
	CHECK(open.open(local, path) == 0);
	auto* content = open.contentFor(local);
	CHECK(content && content->hasReference() && content->referenceAt().secsTo(readAt) == 0 &&
	      content->savedDiffers() == 0 && content->savedAt() == QFileInfo(local).lastModified() &&
	      !content->deviceChanged() && content->fingerprint().isEmpty() && content->referenceFingerprint().isEmpty());
	content->setEditing(true);
	// An edit not saved moves the working copy's count, not the saved one's.
	CHECK(content->overwrite(0, QByteArray("Z")) && content->referenceDiffers() == 1 && content->savedDiffers() == 0);
	CHECK(content->save().isEmpty() && content->savedDiffers() == 1 && saved == QStringList{local} &&
	      content->savedAt() == QFileInfo(local).lastModified());
	CHECK(DeviceBytes::compare(local, path).differs == 1);
	content->discard();
	CHECK(content->savedDiffers() == 1);
	// Known to have changed on the device until it is read from it again.
	int edits = 0;
	QObject::connect(content, &FileContent::editChanged, content, [&] { ++edits; });
	content->setDeviceChanged(true);
	CHECK(content->deviceChanged() && edits == 1);
	content->setDeviceChanged(true);
	CHECK(edits == 1);
	CHECK(content->reload() && content->deviceChanged());
	content->beginReading(local, path);
	CHECK(!content->deviceChanged());
	content->finishReading(true, {});
	CHECK(content->loaded() && content->savedDiffers() == 1);

	// A descriptor's fingerprint from its header, as DescriptorContent writes it.
	QByteArray head("TDS3");
	head.append(QByteArray(12, '\0'));
	for (const auto byte : {0x11, 0x0D, 0xE4, 0x7B, 0xC0, 0x91, 0x2A, 0x3F})
		head.append(static_cast<char>(byte));
	CHECK(FileContent::descriptorFingerprint(head) == QStringLiteral("0x3F2A91C07BE40D11"));
	CHECK(FileContent::descriptorFingerprint(head.left(23)).isEmpty() &&
	      FileContent::descriptorFingerprint(QByteArray("TDS4") + head.mid(4)).isEmpty());
	CHECK(FileContent::descriptorFingerprint(bytesOf(packed)) == telemetry::ux::DescriptorContent(bytesOf(packed)).fingerprint());
	// The connected device's, from the codecs' context, heard on each change.
	quint64 connected = 0;
	bool hasConnected = false;
	FileCodecContext context;
	context.connectedFingerprint = [&](quint64& fingerprint) {
		fingerprint = connected;
		return hasConnected;
	};
	open.setContext(context);
	int heard = 0;
	QObject::connect(content, &FileContent::contextChanged, content, [&] { ++heard; });
	CHECK(content->connectedFingerprint().isEmpty());
	hasConnected = true;
	connected = 0x9B1000000000002AULL;
	open.contextChanged();
	CHECK(heard == 1 && content->connectedFingerprint() == QStringLiteral("0x9B1000000000002A"));
	// A saved descriptor copy and its device's bytes: both fingerprints.
	CHECK(put(local, head + QByteArray(8, 'x')));
	CHECK(DeviceBytes::keep(device, local, path, readAt).isEmpty());
	CHECK(content->reload() && content->fingerprint() == QStringLiteral("0x3F2A91C07BE40D11") &&
	      content->referenceFingerprint() == QStringLiteral("0x3F2A91C07BE40D11"));
	// A content that leaves the model is no longer told.
	open.close(0);
	QCoreApplication::processEvents();
	open.contextChanged();
}

// FL-1f: the device's firmware changed. The project's copy of its descriptor,
// read from the earlier firmware, is kept as a device version with its
// record, once for each fingerprint, the copy itself left as it is; a
// descriptor downloaded is checked against the one read at connect. And the
// Device tree's mark of a file whose copy in the project differs (FL-1e).
void firmwareChange(qt::ConnectionSession& session, DeviceFilesModel& files, const QString& folder)
{
	using telemetry::ux::DeviceBytes;
	using telemetry::ux::FileContent;
	DeviceFileTransfers transfers(&session);
	const auto root = folder + QStringLiteral("/firmware/devices");
	const auto label = QStringLiteral("/Bench");
	// Found only once it is there: nothing is made to look.
	CHECK(transfers.deviceFolderFound(root, label).isEmpty() && !QFileInfo::exists(root));
	const auto device = transfers.deviceFolder(root, label);
	CHECK(!device.isEmpty() && transfers.deviceFolderFound(root, label) == device);
	CHECK(transfers.deviceFolderFound({}, label).isEmpty());
	const auto connectedBytes = bytesOf(packed);
	const auto connected = FileContent::descriptorFingerprint(connectedBytes);
	const auto earlier = bytesOf(richPacked);
	const auto earlierPrint = FileContent::descriptorFingerprint(earlier);
	CHECK(!connected.isEmpty() && !earlierPrint.isEmpty() && connected != earlierPrint);
	const auto descriptorPath = QStringLiteral("/telemetry/descriptor.bin");
	const auto versionsOf = [&](const QString& name) { return device + QStringLiteral("/device versions/") + name; };
	// No copy yet: nothing to keep.
	CHECK(transfers.keepOtherDescriptor(device, versionsOf(QStringLiteral("1"))).isEmpty());
	const auto copy = DeviceFileTransfers::localPathFor(device, descriptorPath);
	CHECK(QDir().mkpath(QFileInfo(copy).absolutePath()));
	const auto put = [](const QString& file, const QByteArray& bytes) {
		QFile out(file);
		const bool written = out.open(QIODevice::WriteOnly | QIODevice::Truncate) && out.write(bytes) == bytes.size();
		DeviceBytes::changed();
		return written;
	};
	const auto read = [](const QString& file) {
		QFile in(file);
		return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray{};
	};
	// The earlier firmware's descriptor, read into the project then.
	CHECK(put(copy, earlier));
	const auto readAt = QDateTime::currentDateTime().addDays(-1);
	CHECK(DeviceBytes::keep(device, copy, descriptorPath, readAt).isEmpty());
	auto other = transfers.keepOtherDescriptor(device, versionsOf(QStringLiteral("1")));
	const auto version = DeviceFileTransfers::localPathFor(versionsOf(QStringLiteral("1")), descriptorPath);
	CHECK(other.value(QStringLiteral("copy")).toString() == earlierPrint &&
	      other.value(QStringLiteral("connected")).toString() == connected &&
	      other.value(QStringLiteral("kept")).toBool() && other.value(QStringLiteral("version")).toString() == version &&
	      !other.contains(QStringLiteral("problem")));
	// The version is the device's bytes as read then, and says so.
	CHECK(read(version) == earlier && DeviceBytes::devicePathOf(version) == descriptorPath);
	const auto kept = DeviceBytes::compare(version, descriptorPath);
	CHECK(kept.known && kept.differs == 0 && kept.readAt.secsTo(readAt) == 0);
	// The copy itself stays: reading the device's file replaces it, as ever.
	CHECK(read(copy) == earlier && DeviceBytes::compare(copy, descriptorPath).known);
	// The next connect finds that fingerprint kept: nothing is copied again.
	other = transfers.keepOtherDescriptor(device, versionsOf(QStringLiteral("2")));
	CHECK(!other.value(QStringLiteral("kept")).toBool() && other.value(QStringLiteral("version")).toString() == version &&
	      !QFileInfo::exists(versionsOf(QStringLiteral("2"))));
	// A copy of the connected device's descriptor, or not a descriptor: nothing.
	CHECK(put(copy, connectedBytes));
	CHECK(transfers.keepOtherDescriptor(device, versionsOf(QStringLiteral("3"))).isEmpty());
	CHECK(put(copy, QByteArray("not a descriptor")));
	CHECK(transfers.keepOtherDescriptor(device, versionsOf(QStringLiteral("3"))).isEmpty());
	CHECK(transfers.keepOtherDescriptor({}, versionsOf(QStringLiteral("3"))).isEmpty() &&
	      !QFileInfo::exists(versionsOf(QStringLiteral("3"))));
	DeviceBytes::forget(copy);

	// A descriptor downloaded is checked against the one read at connect.
	CHECK(put(copy, connectedBytes));
	CHECK(DeviceFileTransfers::descriptorNote(descriptorPath, copy, connectedBytes).isEmpty());
	CHECK(DeviceFileTransfers::descriptorNote(QStringLiteral("/logs/events.csv"), version, connectedBytes).isEmpty());
	CHECK(DeviceFileTransfers::descriptorNote(descriptorPath, version, connectedBytes) ==
	      QStringLiteral("its fingerprint %1 is not the one read at connect (%2): connect again")
	          .arg(earlierPrint, connected));
	CHECK(put(copy, QByteArray("not a descriptor")));
	CHECK(DeviceFileTransfers::descriptorNote(descriptorPath, copy, connectedBytes) ==
	      QStringLiteral("not a descriptor, unlike the one read at connect (%1)").arg(connected));
	CHECK(DeviceFileTransfers::descriptorNote(descriptorPath, copy, {}).isEmpty());
	// The device's own descriptor downloaded: it agrees, and its row says no more.
	const auto descriptorIndex = files.indexOfPath(descriptorPath);
	const auto downloaded = folder + QStringLiteral("/firmware/download/descriptor.bin");
	const auto row = transfers.download(descriptorPath, files.data(descriptorIndex, DeviceFilesModel::FileIndexRole).toInt(),
	                                    static_cast<qulonglong>(connectedBytes.size()), downloaded);
	CHECK(row >= 0 && ended(transfers, row) == DeviceFileTransfers::State::Saved && read(downloaded) == connectedBytes);
	CHECK(transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString() == QStringLiteral("Saved"));

	// FL-1e: the Device tree marks a file whose copy in the device's folder is
	// saved differently from the device's bytes as read.
	const auto events = files.indexOfPath(QStringLiteral("/logs/events.csv"));
	const auto eventsCopy = DeviceFileTransfers::localPathFor(device, QStringLiteral("/logs/events.csv"));
	const QByteArray eventsDevice(reinterpret_cast<const char*>(eventsBytes.data()),
	                              static_cast<qsizetype>(eventsBytes.size()));
	auto eventsSaved = eventsDevice;
	eventsSaved[3] = 'Z';
	eventsSaved[9] = 'Z';
	CHECK(QDir().mkpath(QFileInfo(eventsCopy).absolutePath()) && put(eventsCopy, eventsSaved));
	const auto eventsRead = QDateTime::currentDateTime().addSecs(-30);
	CHECK(DeviceBytes::keepBytes(device, eventsCopy, QStringLiteral("/logs/events.csv"), eventsDevice, eventsRead).isEmpty());
	CHECK(files.copyFolder().isEmpty() && files.data(events, DeviceFilesModel::CopyDiffersRole).toLongLong() == 0);
	int heard = 0;
	const auto watch = QObject::connect(&files, &QAbstractItemModel::dataChanged, &files,
	                                    [&](const QModelIndex&, const QModelIndex&, const QList<int>& roles) {
		                                    if (roles.contains(DeviceFilesModel::CopyDiffersRole))
			                                    ++heard;
	                                    });
	files.setCopyFolder(device);
	CHECK(heard > 0 && files.copyFolder() == device);
	CHECK(files.data(events, DeviceFilesModel::CopyDiffersRole).toLongLong() == 2 &&
	      files.data(events, DeviceFilesModel::CopyReadAtRole).toDateTime().secsTo(eventsRead) == 0);
	// A file without a record, and a folder, are not marked.
	CHECK(files.data(descriptorIndex, DeviceFilesModel::CopyDiffersRole).toLongLong() == 0 &&
	      files.data(files.parent(events), DeviceFilesModel::CopyDiffersRole).toLongLong() == 0);
	CHECK(files.roleNames().value(DeviceFilesModel::CopyDiffersRole) == QByteArrayLiteral("copyDiffers"));
	// Saved back to the device's bytes: told, then no mark.
	CHECK(put(eventsCopy, eventsDevice));
	heard = 0;
	files.refreshCopies();
	CHECK(heard > 0 && files.data(events, DeviceFilesModel::CopyDiffersRole).toLongLong() == 0);
	files.setCopyFolder({});
	QObject::disconnect(watch);
}

void copyStates(const QString& folder)
{
	using telemetry::ux::DeviceBytes;
	const auto deviceFolder = folder + QStringLiteral("/copy-state/Bench [EMU-1]");
	const auto local = deviceFolder + QStringLiteral("/config/settings.csv");
	QDir().mkpath(QFileInfo(local).absolutePath());
	const auto put = [](const QString& path, const QByteArray& bytes) {
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		// Written again within the time the file system tells apart: the
		// comparisons are told, as this program's own writers tell them.
		telemetry::ux::DeviceBytes::changed();
	};
	const QByteArray device("gain,1.5\nperiod,10\n");
	put(local, device);
	const auto readAt = QDateTime::currentDateTime().addSecs(-60);
	CHECK(DeviceBytes::keep(deviceFolder, local, QStringLiteral("/config/settings.csv"), readAt).isEmpty());
	auto state = DeviceFileTransfers::copyState(local, QStringLiteral("/config/settings.csv"));
	CHECK(state.value(QStringLiteral("exists")).toBool() && state.value(QStringLiteral("known")).toBool() &&
	      state.value(QStringLiteral("differs")).toLongLong() == 0 && !state.value(QStringLiteral("written")).toBool());
	CHECK(state.value(QStringLiteral("readAt")).toDateTime().secsTo(readAt) == 0 &&
	      state.value(QStringLiteral("savedAt")).toDateTime().isValid());
	auto saved = device;
	saved[0] = 'G';
	put(local, saved);
	state = DeviceFileTransfers::copyState(local, QStringLiteral("/config/settings.csv"));
	CHECK(state.value(QStringLiteral("known")).toBool() && state.value(QStringLiteral("differs")).toLongLong() == 1);
	put(local, saved + QByteArray("x,1\n"));
	state = DeviceFileTransfers::copyState(local, QStringLiteral("/config/settings.csv"));
	CHECK(state.value(QStringLiteral("differs")).toLongLong() == 1 + 4);
	// The record of another device path is not this copy's.
	state = DeviceFileTransfers::copyState(local, QStringLiteral("/config/other.csv"));
	CHECK(state.value(QStringLiteral("exists")).toBool() && !state.value(QStringLiteral("known")).toBool() &&
	      state.value(QStringLiteral("differs")).toLongLong() == 0);
	DeviceBytes::forget(local);
	state = DeviceFileTransfers::copyState(local, QStringLiteral("/config/settings.csv"));
	CHECK(state.value(QStringLiteral("exists")).toBool() && !state.value(QStringLiteral("known")).toBool() &&
	      !state.contains(QStringLiteral("readAt")) && state.value(QStringLiteral("savedAt")).toDateTime().isValid());
	CHECK(QFile::remove(local));
	state = DeviceFileTransfers::copyState(local, QStringLiteral("/config/settings.csv"));
	CHECK(!state.value(QStringLiteral("exists")).toBool() && !state.value(QStringLiteral("known")).toBool());
}

// A file the host keeps read-only (FL-1c): its reason, no editing, no
// overwrite; a broken copy goes back to the device's bytes by Restore and is
// saved like any edit, then reads again. Another device path, and the same
// bytes opened from disk, stay editable; a path that becomes read-only ends
// editing.
void readOnlyFiles(const QString& folder)
{
	using telemetry::ux::FileContent;
	const auto write = [&](const QString& name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + name;
		QDir().mkpath(QFileInfo(path).absolutePath());
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	const auto readBack = [](const QString& path) {
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
	};
	const auto deviceBytes = descriptorBytes();
	auto changed = deviceBytes;
	changed[changed.size() - 1] = static_cast<char>(changed[changed.size() - 1] ^ 0x5A);
	const auto copy = write(QStringLiteral("read-only/telemetry/descriptor.bin"), changed);
	const auto other = write(QStringLiteral("read-only/config/settings.csv"), QByteArray("a,b\n1,2\n"));
	const auto reason = QStringLiteral("Read-only: the device's firmware makes descriptor.bin. To change its bytes, "
	                                   "save a copy outside the device's folder.");
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	open.setReadOnlyLookup([&](const QString& devicePath) {
		return devicePath == QStringLiteral("/telemetry/descriptor.bin") ? reason : QString{};
	});
	open.setReferenceLookup([&](const QString&, const QString& devicePath) -> std::optional<FileContent::Reference> {
		if (devicePath != QStringLiteral("/telemetry/descriptor.bin"))
			return std::nullopt;
		return FileContent::Reference{deviceBytes, QStringLiteral("the device's bytes as read at 12:04"), false,
		                              QDateTime::currentDateTime()};
	});
	open.open(copy, QStringLiteral("/telemetry/descriptor.bin"));
	auto* content = open.contentFor(copy);
	CHECK(content && content->loaded() && content->readOnlyReason() == reason);
	content->setEditing(true);
	CHECK(!content->editing() && !content->overwrite(0, QByteArray("X")) && !content->modified());
	// Broken: the codec says why; Restore, then Save, and it reads.
	CHECK(!content->decoded() && content->codecProblem().contains(QStringLiteral("fingerprint")));
	CHECK(content->hasReference() && content->referenceDiffers() == 1);
	CHECK(content->restoreReference().isEmpty() && content->modified() && !content->editing());
	CHECK(content->save().isEmpty() && !content->modified() && readBack(copy) == deviceBytes);
	CHECK(content->codecName() == QStringLiteral("Descriptor") && content->decoded() && content->codecProblem().isEmpty());
	CHECK(content->readOnlyReason() == reason);
	// Another device path: editable.
	open.open(other, QStringLiteral("/config/settings.csv"));
	auto* editable = open.contentFor(other);
	editable->setEditing(true);
	CHECK(editable->readOnlyReason().isEmpty() && editable->editing());
	// Its path becoming one the host keeps read-only ends editing.
	editable->setDevicePath(QStringLiteral("/telemetry/descriptor.bin"));
	CHECK(!editable->editing() && editable->readOnlyReason() == reason);
	// The changed bytes from disk, outside any device: editable, and the
	// failing parse only warns.
	const auto loose = write(QStringLiteral("read-only-loose/descriptor-copy.bin"), changed);
	open.open(loose);
	auto* fromDisk = open.contentFor(loose);
	fromDisk->setEditing(true);
	CHECK(fromDisk->readOnlyReason().isEmpty() && fromDisk->editing() && !fromDisk->decoded() &&
	      !fromDisk->codecProblem().isEmpty());
	CHECK(fromDisk->overwrite(0, QByteArray("T")) && fromDisk->editing());
}

// VL-3: Copy as TSV says a value's unit in a column after "value" when any
// row copied declares one, and has no such column when none does.
void valuesTsvUnits()
{
	using telemetry::ux::ValuesContent;
	using telemetry::ux::ValuesTreeModel;
	QByteArray bytes;
	std::array<std::byte, 64> piece{};
	resource::Cursor cursor = 0;
	for (int guard = 0; guard < 100; ++guard) {
		const auto result = limitedValues.read(cursor, piece);
		CHECK(result.status == resource::Status::Ok);
		bytes.append(reinterpret_cast<const char*>(piece.data()), static_cast<qsizetype>(result.written));
		cursor = result.next;
		if (result.eof)
			break;
	}
	ValuesContent values(bytes, QByteArray(reinterpret_cast<const char*>(limitedPacked.data()),
	                                       static_cast<qsizetype>(limitedPacked.size())));
	CHECK(values.valid());
	CHECK(values.textOfAll(QStringLiteral("tsv")) ==
	      QStringLiteral("path\tvalue\tunit\ttype\nlim/Volts\t312.4\tV\tf32\nlim/Count\t3\t\tu16\n"));
	auto* fields = values.fields();
	const auto group = fields->index(0, 0);
	const auto volts = fields->index(0, 0, group);
	const auto count = fields->index(1, 0, group);
	CHECK(fields->data(volts, ValuesTreeModel::LimitsUnitRole).toString() == QStringLiteral("V") &&
	      fields->data(count, ValuesTreeModel::LimitsUnitRole).toString().isEmpty());
	CHECK(values.textOf(volts, QStringLiteral("tsv")) == QStringLiteral("path\tvalue\tunit\ttype\nlim/Volts\t312.4\tV\tf32\n"));
	CHECK(values.textOf(count, QStringLiteral("tsv")) == QStringLiteral("path\tvalue\ttype\nlim/Count\t3\tu16\n"));
}

// How values read, as the designer set them: a 64-bit number whole (and as
// text in JSON, where a number would lose digits), an enum by name with its
// code (the code in JSON), a struct summarised on its row, an array on its
// row and element by element, numbers marked for right alignment.
void valuesFormatting()
{
	using telemetry::ux::ValuesContent;
	using telemetry::ux::ValuesTreeModel;
	QByteArray bytes;
	std::array<std::byte, 64> piece{};
	resource::Cursor cursor = 0;
	for (int guard = 0; guard < 100; ++guard) {
		const auto result = richValues.read(cursor, piece);
		CHECK(result.status == resource::Status::Ok);
		bytes.append(reinterpret_cast<const char*>(piece.data()), static_cast<qsizetype>(result.written));
		cursor = result.next;
		if (result.eof)
			break;
	}
	ValuesContent values(bytes, QByteArray(reinterpret_cast<const char*>(richPacked.data()),
	                                       static_cast<qsizetype>(richPacked.size())));
	CHECK(values.valid() && values.summary() == QStringLiteral("3 Fields in 1 group"));
	auto* fields = values.fields();
	const auto group = fields->index(0, 0);
	const auto big = fields->index(0, 0, group);
	const auto pair = fields->index(1, 0, group);
	const auto samples = fields->index(2, 0, group);
	const auto value = [&](const QModelIndex& index) { return fields->data(index, ValuesTreeModel::ValueRole).toString(); };
	const auto numeric = [&](const QModelIndex& index) { return fields->data(index, ValuesTreeModel::NumericRole).toBool(); };
	CHECK(value(big) == QStringLiteral("18446744073709551615") && numeric(big));
	// A struct and an array come folded: summarised from the data, no rows yet.
	CHECK(value(pair) == QStringLiteral("{voltage 230.5, mode Run (1)}") && !numeric(pair));
	CHECK(value(samples) == QStringLiteral("[-1, 0, 2]"));
	CHECK(fields->rowCount(pair) == 0 && fields->hasChildren(pair) && fields->canFetchMore(pair));
	CHECK(fields->rowCount(samples) == 0 && fields->hasChildren(samples) && !fields->hasChildren(big));
	// Copy reads the data, so what is not opened is not lost.
	const auto json = values.textOfAll(QStringLiteral("json"));
	CHECK(json.contains(QStringLiteral("\"Big\": \"18446744073709551615\"")) &&
	      json.contains(QStringLiteral("\"mode\": 1")) && json.contains(QStringLiteral("\"voltage\": 230.5")) &&
	      json.contains(QStringLiteral("\"Samples\": [")));
	CHECK(values.textOfAll(QStringLiteral("tsv")).contains(QStringLiteral("rich/Pair.mode\tRun (1)\t")));
	CHECK(values.textOf(pair, QStringLiteral("text")) == QStringLiteral("Pair\n  voltage = 230.5\n  mode = Run (1)\n"));
	// Opened, the rows come, filled from the shown snapshot.
	fields->fetchMore(pair);
	fields->fetchMore(samples);
	CHECK(fields->rowCount(pair) == 2 && !fields->canFetchMore(pair) && fields->rowCount(samples) == 3);
	const auto voltage = fields->index(0, 0, pair);
	const auto mode = fields->index(1, 0, pair);
	CHECK(value(voltage) == QStringLiteral("230.5") && numeric(voltage));
	CHECK(value(mode) == QStringLiteral("Run (1)") && !numeric(mode));
	CHECK(values.pathOf(mode) == QStringLiteral("rich/Pair.mode"));
	CHECK(value(fields->index(0, 0, samples)) == QStringLiteral("-1"));
	CHECK(values.textOf(samples, QStringLiteral("text")) == QStringLiteral("Samples = [-1, 0, 2]\n"));
	CHECK(values.textOfAll(QStringLiteral("json")) == json);
	// A newer snapshot reaches the rows made since.
	rich.pair.voltage = 231.0f;
	CHECK(values.update(readWhole(richValues)).isEmpty());
	CHECK(value(voltage) == QStringLiteral("231") && fields->data(voltage, ValuesTreeModel::ChangedRole).toBool() &&
	      value(pair) == QStringLiteral("{voltage 231, mode Run (1)}"));
	// As Details writes it (NU-1); JSON's number is the same one either way.
	for (const auto& [number, meant] : {std::pair{0.2f, "0.2"}, {100000.0f, "100000"}, {1e-5f, "1e-05"}}) {
		rich.pair.voltage = number;
		CHECK(values.update(readWhole(richValues)).isEmpty());
		CHECK(value(voltage) == QLatin1String(meant) &&
		      value(pair) == QStringLiteral("{voltage %1, mode Run (1)}").arg(QLatin1String(meant)));
	}
	CHECK(values.textOfAll(QStringLiteral("json")).contains(QStringLiteral("\"voltage\": 1e-05")));
	rich.pair.voltage = 230.5f;
}

// A large array opens as ranges of 256, as Eclipse shows one; Find makes
// only the rows that lead to a match, wherever it is; Copy writes
// the elements not made yet from the data, and under Find only what is shown.
void lazyValues()
{
	using telemetry::ux::ValuesContent;
	using telemetry::ux::ValuesTreeModel;
	for (std::size_t i = 0; i < wide.counts.size(); ++i)
		wide.counts[i] = static_cast<std::uint16_t>(i);
	for (std::size_t i = 0; i < wide.pairs.size(); ++i)
		wide.pairs[i] = Pair{static_cast<float>(i), i % 2 ? Mode::Run : Mode::Idle};
	const auto bytes = readWhole(wideValues);
	const auto descriptorBytes = bytesOf(widePacked);
	const auto name = [](QAbstractItemModel* model, const QModelIndex& index) { return model->data(index).toString(); };
	const auto value = [](QAbstractItemModel* model, const QModelIndex& index) {
		return model->data(index, ValuesTreeModel::ValueRole).toString();
	};
	{
		ValuesContent values(bytes, descriptorBytes);
		CHECK(values.valid());
		auto* fields = values.fields();
		// Indexes of the shown model are taken again after anything that changes its rows.
		const auto field = [&](int row) { return fields->index(row, 0, fields->index(0, 0)); };
		const auto range = [&](int row) { return fields->index(row, 0, field(0)); };
		const auto element = [&](int inRange, int row) { return fields->index(row, 0, range(inRange)); };
		const auto type = [&](const QModelIndex& index) { return fields->data(index, ValuesTreeModel::TypeRole).toString(); };
		CHECK(value(fields, field(0)) == QStringLiteral("[0, 1, 2, 3, 4, 5, 6, 7, …]") && fields->rowCount(field(0)) == 0);
		fields->fetchMore(field(0));
		// As Eclipse shows a long array: ranges of 256, each opening like any row.
		CHECK(fields->rowCount(field(0)) == 3 && name(fields, range(0)) == QStringLiteral("[0 … 255]") &&
		      name(fields, range(2)) == QStringLiteral("[512 … 599]") && type(range(2)) == QStringLiteral("88 items") &&
		      fields->rowCount(range(1)) == 0 && fields->hasChildren(range(1)) && fields->canFetchMore(range(1)));
		// A range has no path or value of its own, and Find never takes it for a match.
		CHECK(values.pathOf(range(1)).isEmpty() && values.valueOf(range(1)).isEmpty());
		CHECK(values.setFilter(QStringLiteral("256 …")) == 0 && values.setFilter(QString()) == 0);
		// Copy of a range: its elements, from the data, opened or not.
		const auto rangeTsv = values.textOf(range(1), QStringLiteral("tsv"));
		CHECK(rangeTsv.contains(QStringLiteral("wide/Counts[300]\t300\tu16")) &&
		      !rangeTsv.contains(QStringLiteral("wide/Counts[255]")) && !rangeTsv.contains(QStringLiteral("wide/Counts[512]")));
		CHECK(values.textOf(field(0), QStringLiteral("tsv")).contains(QStringLiteral("wide/Counts[599]\t599\tu16")));
		fields->fetchMore(range(2));
		CHECK(fields->rowCount(range(2)) == 88 && name(fields, element(2, 87)) == QStringLiteral("[599]") &&
		      value(fields, element(2, 87)) == QStringLiteral("599") && values.pathOf(element(2, 87)) == QStringLiteral("wide/Counts[599]"));
		// A newer snapshot reaches every made element, through the ranges.
		wide.counts[599] = 9999;
		CHECK(values.update(readWhole(wideValues)).isEmpty());
		CHECK(value(fields, element(2, 87)) == QStringLiteral("9999") &&
		      fields->data(element(2, 87), ValuesTreeModel::ChangedRole).toBool() && values.changedCount() == 1);
		// The Field is marked by its bytes, and its group counts it.
		CHECK(fields->data(field(0), ValuesTreeModel::ChangedRole).toBool() &&
		      fields->data(fields->index(0, 0), ValuesTreeModel::ChangedFieldsRole).toInt() == 1);
		wide.counts[599] = 599;
		// A folded Field whose change lies past its summary: marked all the same,
		// one change; with Counts changed back, two Fields of the group changed.
		wide.pairs[299].voltage = 1000.0f;
		CHECK(values.update(readWhole(wideValues)).isEmpty());
		CHECK(fields->rowCount(field(1)) == 0 && fields->data(field(1), ValuesTreeModel::ChangedRole).toBool() &&
		      fields->data(fields->index(0, 0), ValuesTreeModel::ChangedFieldsRole).toInt() == 2 &&
		      values.changedCount() == 2);
		wide.pairs[299].voltage = 299.0f;
		CHECK(values.update(readWhole(wideValues)).isEmpty());
		CHECK(!fields->data(field(0), ValuesTreeModel::ChangedRole).toBool() &&
		      fields->data(fields->index(0, 0), ValuesTreeModel::ChangedFieldsRole).toInt() == 1);

		// An array of structs, not opened: Copy has all of it.
		const auto pairs = field(1);
		CHECK(fields->rowCount(pairs) == 0);
		const auto pairsText = values.textOf(pairs, QStringLiteral("text"));
		CHECK(pairsText.contains(QStringLiteral("  [299]\n    voltage = 299\n    mode = Run (1)\n")));
		CHECK(values.textOf(pairs, QStringLiteral("json")).contains(QStringLiteral("\"voltage\": 299")));
		// Find into it: every element's mode, the rows that lead there made.
		CHECK(values.setFilter(QStringLiteral("mode")) == 300 && !values.findLimited());
		const auto shownPairs = fields->index(0, 0, fields->index(0, 0));
		CHECK(name(fields, shownPairs) == QStringLiteral("Pairs") && fields->rowCount(shownPairs) == 2 &&
		      fields->rowCount(fields->index(1, 0, shownPairs)) == 44);
		const auto modeTsv = values.textOf(shownPairs, QStringLiteral("tsv"));
		CHECK(modeTsv.contains(QStringLiteral("wide/Pairs[299].mode\tRun (1)\t")) &&
		      !modeTsv.contains(QStringLiteral("voltage")) && !modeTsv.contains(QStringLiteral("Counts")));
		CHECK(values.setFilter(QString()) == 0);
	}
	{
		// Find for one element far past the first step: its steps are made.
		ValuesContent values(bytes, descriptorBytes);
		auto* fields = values.fields();
		// First, Live with the array folded: a change past its summary still marks it.
		wide.counts[20] = 7777;
		CHECK(values.update(readWhole(wideValues)).isEmpty());
		CHECK(fields->rowCount(fields->index(0, 0, fields->index(0, 0))) == 0 &&
		      fields->data(fields->index(0, 0, fields->index(0, 0)), ValuesTreeModel::ChangedRole).toBool() &&
		      values.changedCount() == 1);
		wide.counts[20] = 20;
		CHECK(values.update(readWhole(wideValues)).isEmpty());
		// Opened, with the change in an element not made yet: marked and counted once.
		fields->fetchMore(fields->index(0, 0, fields->index(0, 0)));
		wide.counts[400] = 7777;
		CHECK(values.update(readWhole(wideValues)).isEmpty());
		CHECK(fields->rowCount(fields->index(0, 0, fields->index(0, 0))) == 3 &&
		      fields->data(fields->index(0, 0, fields->index(0, 0)), ValuesTreeModel::ChangedRole).toBool() &&
		      values.changedCount() == 1);
		wide.counts[400] = 400;
		CHECK(values.update(readWhole(wideValues)).isEmpty());
		// Find for the last element: only its range is made on the way.
		CHECK(values.setFilter(QStringLiteral("Counts[599]")) == 1 && !values.findLimited());
		const auto counts = fields->index(0, 0, fields->index(0, 0));
		const auto last = fields->index(0, 0, counts);
		CHECK(fields->rowCount(counts) == 1 && name(fields, last) == QStringLiteral("[512 … 599]") &&
		      fields->rowCount(last) == 1 && value(fields, fields->index(0, 0, last)) == QStringLiteral("599"));
		// Copied as JSON under Find: through the range, only what is shown.
		const auto shownJson = values.textOf(counts, QStringLiteral("json"));
		CHECK(shownJson.contains(QStringLiteral("599")) && !shownJson.contains(QStringLiteral("598")));
		CHECK(values.setFilter(QString()) == 0 && fields->rowCount(fields->index(0, 0, fields->index(0, 0))) == 3 &&
		      fields->rowCount(fields->index(0, 0, fields->index(0, 0, fields->index(0, 0)))) == 0);
	}
	{
		// The most elements an array may have: 256 ranges, and Live through them.
		// One token is larger than a READ here, so it is read whole.
		for (std::size_t i = 0; i < longest.bytes.size(); ++i)
			longest.bytes[i] = static_cast<std::uint8_t>(i % 251);
		ValuesContent values(readWhole(longValues, 70000), bytesOf(longPacked));
		CHECK(values.valid());
		auto* fields = values.fields();
		const auto array = [&] { return fields->index(0, 0, fields->index(0, 0)); };
		fields->fetchMore(array());
		CHECK(fields->rowCount(array()) == 256 &&
		      name(fields, fields->index(255, 0, array())) == QStringLiteral("[65280 … 65535]"));
		// Find the very last element: one range of 256 made on the way.
		CHECK(values.setFilter(QStringLiteral("Bytes[65535]")) == 1 && !values.findLimited());
		CHECK(values.setFilter(QString()) == 0);
		const auto lastRange = fields->index(255, 0, array());
		CHECK(fields->rowCount(lastRange) == 256 && fields->rowCount(fields->index(254, 0, array())) == 0 &&
		      name(fields, fields->index(255, 0, lastRange)) == QStringLiteral("[65535]") &&
		      value(fields, fields->index(255, 0, lastRange)) == QString::number(65535 % 251));
		// Live reaches it through the range.
		longest.bytes[65535] = 250;
		CHECK(values.update(readWhole(longValues, 70000)).isEmpty());
		CHECK(value(fields, fields->index(255, 0, lastRange)) == QStringLiteral("250") &&
		      fields->data(fields->index(255, 0, lastRange), ValuesTreeModel::ChangedRole).toBool());
	}
}

// A descriptor whose types nest and repeat opens at once: members are made
// when a row is opened, Find makes the rows to its matches up to a bound,
// and Copy writes members from the schema - up to a bound it then names.
void lazyDescriptor()
{
	using telemetry::ux::DescriptorContent;
	QElapsedTimer clock;
	clock.start();
	DescriptorContent decoded(bytesOf(deepPacked));
	const auto openMs = clock.elapsed();
	CHECK(decoded.valid() && decoded.fieldCount() == 20);
	auto* model = decoded.endpoints();
	const auto group = model->index(0, 0);
	CHECK(model->data(group).toString() == QStringLiteral("deep") && model->rowCount(group) == 20);
	const auto first = model->index(0, 0, group);
	CHECK(model->data(first).toString() == QStringLiteral("d000"));
	CHECK(model->rowCount(first) == 0 && model->hasChildren(first) && model->canFetchMore(first));
	model->fetchMore(first);
	CHECK(model->rowCount(first) == 4 && !model->canFetchMore(first));
	const auto a = model->index(0, 0, first);
	CHECK(model->data(a).toString() == QStringLiteral("a") && decoded.pathOf(a) == QStringLiteral("deep/d000.a") &&
	      model->rowCount(a) == 0 && model->hasChildren(a));

	// Copy of an endpoint not opened: its whole member tree, and no rows made.
	const auto second = model->index(1, 0, group);
	clock.restart();
	const auto lines = decoded.textOf(second, QStringLiteral("text"));
	const auto copyOneMs = clock.elapsed();
	CHECK(lines.count(QLatin1Char('\n')) == 1 + 54612 && model->rowCount(second) == 0 && decoded.copyNote().isEmpty());
	// The fifth column is the named type (v3.1); an f32 has none, and nothing
	// is declared for it (DV-2).
	CHECK(decoded.textOf(second, QStringLiteral("tsv"))
	          .contains(QStringLiteral("deep/d001.a.a.a.a.a.a.a.x\tmember\tf32\t\t\t\t\t\t\t\n")));
	CHECK(decoded.textOf(second, QStringLiteral("json")).contains(QStringLiteral("\"members\"")));

	// Find by path into members not made: the way there made, one match. The
	// search looks at so many members, then says it may have missed some.
	CHECK(decoded.setFilter(QStringLiteral("d002.b.c")) == 1 && decoded.findLimited());
	// Find with more matches than it opens: it stops at the bound and says so.
	clock.restart();
	const auto found = decoded.setFilter(QStringLiteral("y"));
	const auto findMs = clock.elapsed();
	CHECK(found == static_cast<int>(DescriptorContent::maxFindMatches) && decoded.findLimited());
	CHECK(decoded.setFilter(QString()) == 0 && !decoded.findLimited() && model->rowCount(group) == 20);

	// Copy of everything: past the bound, cut short and saying so.
	clock.restart();
	const auto all = decoded.textOfAll(QStringLiteral("text"));
	const auto copyAllMs = clock.elapsed();
	CHECK(all.endsWith(QStringLiteral("rows; the rest was not copied\n")) &&
	      all.count(QLatin1Char('\n')) == static_cast<qsizetype>(DescriptorContent::maxCopiedRows) + 1);
	CHECK(decoded.copyNote().startsWith(QStringLiteral("Copied the first 500000 rows")) && !decoded.findLimitText().isEmpty());
	CHECK(decoded.textOfAll(QStringLiteral("json")).contains(QStringLiteral("\"…\"")));
	std::printf("descriptor %lld bytes, 20 x 54612 member rows: open %lld ms, copy one %lld ms, find %lld ms, "
	            "copy all %lld ms\n",
	            static_cast<long long>(deepPacked.size()), static_cast<long long>(openMs), static_cast<long long>(copyOneMs),
	            static_cast<long long>(findMs), static_cast<long long>(copyAllMs));
	CHECK(openMs < 500 && findMs < 5000 && copyAllMs < 10000);
}

// Groups at any depth (DV-1): the Descriptor and Values views draw the Device
// tree's shape - one tree of groups, subgroups first, "/" paths, each row's
// kind - and a changed Field counts on every group above it.
void nestedTrees()
{
	using telemetry::ux::DescriptorContent;
	using telemetry::ux::DescriptorTreeModel;
	using telemetry::ux::ValuesContent;
	using telemetry::ux::ValuesTreeModel;
	DescriptorContent decoded(bytesOf(nestPacked));
	CHECK(decoded.valid() && decoded.fieldCount() == 4 && decoded.groupCount() == 3);
	auto* rows = decoded.endpoints();
	const auto text = [](const QAbstractItemModel* m, const QModelIndex& at, int role = Qt::DisplayRole) {
		return m->data(at, role).toString();
	};
	CHECK(rows->rowCount() == 2 && text(rows, rows->index(0, 0)) == QStringLiteral("plant") &&
	      text(rows, rows->index(1, 0)) == QStringLiteral("aux"));
	const auto plant = rows->index(0, 0);
	const auto meter = rows->index(0, 0, plant);
	CHECK(text(rows, meter) == QStringLiteral("meter") &&
	      text(rows, meter, DescriptorTreeModel::KindRole) == QStringLiteral("group") &&
	      text(rows, meter, DescriptorTreeModel::ShownKindRole) == QStringLiteral("group"));
	CHECK(text(rows, rows->index(1, 0, plant)) == QStringLiteral("Mode") &&
	      decoded.pathOf(rows->index(1, 0, plant)) == QStringLiteral("plant/Mode") &&
	      text(rows, rows->index(1, 0, plant), DescriptorTreeModel::ShownKindRole) == QStringLiteral("value"));
	CHECK(text(rows, plant, DescriptorTreeModel::CountTextRole) == QStringLiteral("3 Fields in 1 group") &&
	      text(rows, meter, DescriptorTreeModel::CountTextRole) == QStringLiteral("2 Fields"));
	const auto pair = rows->index(1, 0, meter);
	CHECK(decoded.pathOf(pair) == QStringLiteral("plant/meter/Pair") &&
	      text(rows, pair, DescriptorTreeModel::ShownKindRole) == QStringLiteral("struct"));
	rows->fetchMore(pair);
	CHECK(rows->rowCount(pair) == 2 && decoded.pathOf(rows->index(0, 0, pair)) == QStringLiteral("plant/meter/Pair.voltage"));

	ValuesContent values(readWhole(nestValues), bytesOf(nestPacked));
	CHECK(values.valid() && values.summary() == QStringLiteral("4 Fields in 3 groups"));
	auto* fields = values.fields();
	const auto vPlant = fields->index(0, 0);
	const auto vAux = fields->index(1, 0);
	const auto vMeter = fields->index(0, 0, vPlant);
	CHECK(fields->rowCount() == 2 && text(fields, vMeter) == QStringLiteral("meter") &&
	      text(fields, vMeter, ValuesTreeModel::ShownKindRole) == QStringLiteral("group") &&
	      fields->data(vMeter, ValuesTreeModel::CountRole).toInt() == 2 &&
	      fields->data(vPlant, ValuesTreeModel::CountRole).toInt() == 3);
	// Each Field's value is its own, whatever order the file gives them in.
	const auto vMode = fields->index(1, 0, vPlant);
	const auto vVolts = fields->index(0, 0, vMeter);
	const auto vCount = fields->index(0, 0, vAux);
	CHECK(text(fields, vMode) == QStringLiteral("Mode") && text(fields, vMode, ValuesTreeModel::ValueRole) == QStringLiteral("7") &&
	      values.pathOf(vMode) == QStringLiteral("plant/Mode"));
	CHECK(values.pathOf(vVolts) == QStringLiteral("plant/meter/Volts") &&
	      text(fields, vVolts, ValuesTreeModel::ValueRole) == QStringLiteral("231.5") &&
	      text(fields, vVolts, ValuesTreeModel::ShownKindRole) == QStringLiteral("value"));
	CHECK(values.pathOf(vCount) == QStringLiteral("aux/Count") && text(fields, vCount, ValuesTreeModel::ValueRole) == QStringLiteral("3"));
	const auto vPair = fields->index(1, 0, vMeter);
	CHECK(text(fields, vPair, ValuesTreeModel::ShownKindRole) == QStringLiteral("struct"));
	fields->fetchMore(vPair);
	CHECK(fields->rowCount(vPair) == 2 && values.pathOf(fields->index(0, 0, vPair)) == QStringLiteral("plant/meter/Pair.voltage") &&
	      text(fields, fields->index(0, 0, vPair), ValuesTreeModel::ShownKindRole) == QStringLiteral("value"));
	const auto tsv = values.textOfAll(QStringLiteral("tsv"));
	CHECK(tsv.contains(QStringLiteral("plant/meter/Volts\t231.5\tf32\n")) && tsv.contains(QStringLiteral("aux/Count\t3\tu16\n")) &&
	      tsv.contains(QStringLiteral("plant/Mode\t7\tu32\n")));
	CHECK(values.textOfAll(QStringLiteral("text")).contains(QStringLiteral("plant\n  meter\n    Volts = 231.5\n")));
	// Find by the path.
	CHECK(values.setFilter(QStringLiteral("meter/Volts")) == 1 && values.setFilter(QString()) == 0);
	// A changed Field counts on its group and on every group above it.
	nest.volts = 232.0f;
	CHECK(values.update(readWhole(nestValues)).isEmpty() && values.changedCount() == 1);
	CHECK(fields->data(vVolts, ValuesTreeModel::ChangedRole).toBool() &&
	      fields->data(vMeter, ValuesTreeModel::ChangedFieldsRole).toInt() == 1 &&
	      fields->data(vPlant, ValuesTreeModel::ChangedFieldsRole).toInt() == 1 &&
	      fields->data(vAux, ValuesTreeModel::ChangedFieldsRole).toInt() == 0);
	CHECK(values.update(readWhole(nestValues)).isEmpty() &&
	      fields->data(vPlant, ValuesTreeModel::ChangedFieldsRole).toInt() == 0);
	nest.volts = 231.5f;
}

// Ten megabytes of values open, take a snapshot, find and copy within bounds.
void bigValues()
{
	using telemetry::ux::ValuesContent;
	for (std::size_t field = 0; field < waveCount; ++field)
		for (std::size_t i = 0; i < waveLength; ++i)
			waves[field][i] = static_cast<float>(field) + static_cast<float>(i) / 64.0f;
	QElapsedTimer clock;
	clock.start();
	const auto bytes = readWhole(waveValues);
	const auto readMs = clock.elapsed();
	CHECK(bytes.size() == 24 + static_cast<qsizetype>(waveCount * (1 + waveLength * 4)) && bytes.size() > 10000000);
	clock.restart();
	ValuesContent values(bytes, bytesOf(wavePacked));
	const auto openMs = clock.elapsed();
	CHECK(values.valid() && values.summary() == QStringLiteral("160 Fields in 1 group"));
	auto* fields = values.fields();
	const auto group = fields->index(0, 0);
	const auto wave = fields->index(3, 0, group);
	CHECK(fields->data(wave).toString() == QStringLiteral("w003") && fields->rowCount(wave) == 0);
	clock.restart();
	fields->fetchMore(wave);
	fields->fetchMore(fields->index(0, 0, wave));
	const auto openFieldMs = clock.elapsed();
	// 16 000 elements: 63 ranges, the first opened.
	CHECK(fields->rowCount(wave) == 63 && fields->rowCount(fields->index(0, 0, wave)) == 256 &&
	      fields->data(fields->index(1, 0, fields->index(0, 0, wave)), telemetry::ux::ValuesTreeModel::ValueRole).toString() ==
	          QStringLiteral("3.015625"));
	clock.restart();
	CHECK(values.update(bytes).isEmpty() && values.changedCount() == 0);
	const auto snapshotMs = clock.elapsed();
	clock.restart();
	const auto found = values.setFilter(QStringLiteral("[15999]"));
	const auto findMs = clock.elapsed();
	CHECK(found > 0 && values.findLimited());
	CHECK(values.setFilter(QString()) == 0);
	// The rows Find made stay within its bound, even inside one long array.
	int made = 0;
	for (int row = 0; row < fields->rowCount(group); ++row)
		made += fields->rowCount(fields->index(row, 0, group));
	CHECK(made > 0 && made <= static_cast<int>(ValuesContent::maxFindRows + ValuesContent::rangeSize + waveCount));
	// A snapshot fills every row made so far.
	clock.restart();
	CHECK(values.update(bytes).isEmpty());
	const auto snapshotAfterFindMs = clock.elapsed();
	clock.restart();
	const auto all = values.textOfAll(QStringLiteral("tsv"));
	const auto copyMs = clock.elapsed();
	CHECK(all.endsWith(QStringLiteral("rows; the rest was not copied\n")) && !values.copyNote().isEmpty() &&
	      !values.findLimitText().isEmpty());
	// JSON cut short leaves out what it did not reach: no null, which would read as unavailable.
	const auto json = values.textOfAll(QStringLiteral("json"));
	CHECK(json.contains(QStringLiteral("\"…\"")) && !json.contains(QStringLiteral("null")));
	std::printf("values %lld bytes: read %lld ms, open %lld ms, open a Field %lld ms, snapshot %lld ms, find %lld ms, "
	            "snapshot with %d rows made %lld ms, copy %lld ms\n",
	            static_cast<long long>(bytes.size()), static_cast<long long>(readMs), static_cast<long long>(openMs),
	            static_cast<long long>(openFieldMs), static_cast<long long>(snapshotMs), static_cast<long long>(findMs),
	            made, static_cast<long long>(snapshotAfterFindMs), static_cast<long long>(copyMs));
	CHECK(openMs < 1000 && snapshotMs < 1000 && openFieldMs < 200 && findMs < 5000 && copyMs < 10000 &&
	      snapshotAfterFindMs < 2000);
}

// Live against a real session: the device's values.bin read again and again
// into memory - each read whole, never two at once, starts at least the
// period apart and never below 200 ms - the device's changes arriving; a
// lost connection waits and says so, and the reads go on when it is back. The
// viewer reaches it through connectTelemetryDevice, which also reads values
// against the connected device's descriptor.

// A third-party-compatible QObject reader: no SDK or QML engine is involved.
class RetirementReader final : public QObject {
public:
	RetirementReader(int& stopped, QObject* parent) : QObject(parent), stopped_(stopped)
	{
		setProperty("running", true);
	}
	std::function<void()> onStop;
protected:
	bool event(QEvent* event) override
	{
		if (event->type() == QEvent::DynamicPropertyChange &&
		    static_cast<QDynamicPropertyChangeEvent*>(event)->propertyName() == "running" &&
		    !property("running").toBool()) {
			++stopped_;
			QPointer<RetirementReader> alive(this);
			if (onStop)
				onStop();
			if (!alive)
				return true;
		}
		return QObject::event(event);
	}
private:
	int& stopped_;
};

void fileAppendPublication(const QString& folder)
{
	using telemetry::ux::OpenFiles;
	const auto local = folder + QStringLiteral("/append-publication.bin");
	const auto earlier = folder + QStringLiteral("/append-earlier.bin");
	const auto replacement = folder + QStringLiteral("/append-replacement.bin");
	const auto devicePath = QStringLiteral("/append-publication.bin");
	QObject callbacks;
	for (const bool reading : {false, true}) {
		const auto open = [&](OpenFiles& files) {
			return reading ? files.reading(local, devicePath) : files.open(local, devicePath);
		};
		{
			OpenFiles files;
			bool closed = false;
			QObject::connect(&files, &OpenFiles::countChanged, &callbacks, [&] {
				if (!closed && files.count() == 1) {
					closed = true;
					files.close(0);
				}
			});
			CHECK(open(files) == -1);
			CHECK(closed && files.count() == 0 && !files.contentFor(local));
		}
		{
			QPointer<OpenFiles> files = new OpenFiles;
			QObject::connect(files, &OpenFiles::countChanged, &callbacks, [&] {
				delete files.data();
			});
			CHECK(open(*files) == -1);
			CHECK(!files);
		}
		{
			QPointer<OpenFiles> files = new OpenFiles;
			int countNotices = 0;
			QObject::connect(files, &OpenFiles::countChanged, &callbacks, [&] { ++countNotices; });
			QObject::connect(files, &QAbstractItemModel::rowsInserted, &callbacks, [&] {
				delete files.data();
			});
			CHECK(open(*files) == -1);
			CHECK(!files && countNotices == 0);
		}
		{
			OpenFiles files;
			CHECK(files.open(earlier) == 0);
			bool shifted = false;
			QObject::connect(&files, &OpenFiles::countChanged, &callbacks, [&] {
				if (!shifted && files.count() == 2) {
					shifted = true;
					files.close(0);
				}
			});
			CHECK(open(files) == 0);
			CHECK(shifted && files.count() == 1 && files.rowOf(local) == 0 && !files.contentFor(earlier));
			CHECK(files.contentFor(local)->devicePath() == devicePath);
			CHECK(files.contentFor(local)->loading() == reading);
		}
		{
			OpenFiles files;
			bool replaced = false;
			QObject::connect(&files, &OpenFiles::countChanged, &callbacks, [&] {
				if (!replaced && files.count() == 1) {
					replaced = true;
					files.close(0);
					CHECK(files.open(replacement) == 0);
				}
			});
			CHECK(open(files) == -1);
			CHECK(replaced && files.count() == 1 && !files.contentFor(local));
			CHECK(files.contentFor(replacement)->localFile() == replacement &&
			      files.contentFor(replacement)->devicePath().isEmpty() &&
			      !files.contentFor(replacement)->loading());
		}
	}
}

void fileViewRetirement(const QString& folder)
{
	using telemetry::ux::FileContent;
	using telemetry::ux::OpenFiles;
	int created = 0, stopped = 0;
	QStringList paths;
	FileContent::LiveFactory factory = [&](const QString& path, QObject* parent) -> QObject* {
		++created;
		paths.push_back(path);
		return new RetirementReader(stopped, parent);
	};
	FileContent content;
	content.setLiveFactory(&factory);
	content.setDevicePath(QStringLiteral("/old.bin"));
	content.stopLive();
	CHECK(created == 0 && stopped == 0); // Retirement does not materialize Live.
	QPointer<QObject> old(content.live());
	CHECK(created == 1 && old && old->property("running").toBool());
	content.stopLive();
	content.stopLive();
	CHECK(stopped == 1 && !old->property("running").toBool());
	old->setProperty("running", true);
	content.setDevicePath(QStringLiteral("/new.bin"));
	CHECK(stopped == 2 && old && !old->property("running").toBool() && created == 1);
	QPointer<QObject> replacement(content.live());
	CHECK(replacement && replacement != old && paths.back() == QStringLiteral("/new.bin"));
	content.beginReading(folder + QStringLiteral("/not-yet-downloaded.bin"), QStringLiteral("/third.bin"));
	CHECK(stopped == 3 && replacement && !replacement->property("running").toBool());
	CHECK(content.live() != replacement && paths.back() == QStringLiteral("/third.bin"));

	OpenFiles open;
	open.setLiveFactory(factory);
	const auto local = folder + QStringLiteral("/retirement.bin");
	// Read from the device, as a user's tab is: a copy opened from disk has no Live.
	const auto row = open.reading(local, QStringLiteral("/retirement.bin"));
	auto* file = open.contentFor(local);
	QPointer<QObject> reader(file->live());
	bool stoppedBeforeRemove = false;
	unsigned removals = 0, deaths = 0;
	QObject callbacks;
	QObject::connect(&open, &QAbstractItemModel::rowsAboutToBeRemoved, &callbacks,
	                 [&](const QModelIndex&, int, int) { ++removals; });
	const auto removalCheck = QObject::connect(&open, &QAbstractItemModel::rowsAboutToBeRemoved, &callbacks,
	                 [&](const QModelIndex&, int, int) { stoppedBeforeRemove = file->retiring() && reader && !reader->property("running").toBool(); });
	QObject::connect(reader, &QObject::destroyed, &callbacks, [&] { ++deaths; });
	open.close(row);
	CHECK(stoppedBeforeRemove && removals == 1 && open.count() == 0 && reader && deaths == 0);
	QObject::disconnect(removalCheck);
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	CHECK(!reader && deaths == 1);
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	CHECK(deaths == 1);
	const auto beforeUnused = created;
	const auto unused = folder + QStringLiteral("/unused.bin");
	const auto unusedRow = open.open(unused, QStringLiteral("/unused.bin"));
	auto* unusedContent = open.contentFor(unused);
	bool noLazyReader = false;
	QObject::connect(unusedContent, &FileContent::retiringChanged, &callbacks,
	                 [&] { noLazyReader = unusedContent->retiring() && !unusedContent->live(); });
	open.close(unusedRow);
	CHECK(noLazyReader && created == beforeUnused && open.count() == 0);

	const auto reentrant = open.reading(local, QStringLiteral("/retirement.bin"));
	auto* nestedReader = static_cast<RetirementReader*>(open.contentFor(local)->live());
	nestedReader->onStop = [&] { open.close(reentrant); };
	const auto beforeReentrant = removals;
	open.close(reentrant);
	CHECK(open.count() == 0 && removals == beforeReentrant + 1);

	QPointer<OpenFiles> deletedOwner = new OpenFiles;
	const auto deletedRow = deletedOwner->open(local, QStringLiteral("/retirement.bin"));
	QObject::connect(deletedOwner->contentFor(local), &FileContent::retiringChanged, &callbacks,
	                 [&] { delete deletedOwner.data(); });
	deletedOwner->close(deletedRow);
	CHECK(!deletedOwner);

	// beginReading stops an existing reader before changing its models. That
	// notification may legitimately alter this owner's row list.
	OpenFiles shifted;
	shifted.setLiveFactory(factory);
	const auto earlier = folder + QStringLiteral("/earlier.bin");
	shifted.open(earlier, QStringLiteral("/earlier.bin"));
	shifted.reading(local, QStringLiteral("/retirement.bin"));
	auto* shiftingReader = static_cast<RetirementReader*>(shifted.contentFor(local)->live());
	shiftingReader->onStop = [&] { shifted.close(shifted.rowOf(earlier)); };
	CHECK(shifted.reading(local, QStringLiteral("/retirement.bin")) == 0 && shifted.count() == 1 &&
	      shifted.contentFor(local)->loading());
	shiftingReader->setProperty("running", true);
	shiftingReader->onStop = [&] { shifted.close(shifted.rowOf(local)); };
	CHECK(shifted.reading(local, QStringLiteral("/retirement.bin")) == -1 && shifted.count() == 0);

	QPointer<OpenFiles> deletedDuringRead = new OpenFiles;
	deletedDuringRead->setLiveFactory([](const QString& path, QObject* parent) -> QObject* {
		return new telemetry::ux::DeviceFileLive(nullptr, nullptr, path, parent);
	});
	deletedDuringRead->reading(local, QStringLiteral("/retirement.bin"));
	auto* deletingReader = qobject_cast<telemetry::ux::DeviceFileLive*>(deletedDuringRead->contentFor(local)->live());
	deletingReader->setRunning(true); // Waiting for a device, no submitted read.
	QObject::connect(deletingReader, &telemetry::ux::DeviceFileLive::stateChanged, &callbacks,
	                 [&] { delete deletedDuringRead.data(); });
	CHECK(deletedDuringRead->reading(local, QStringLiteral("/retirement.bin")) == -1 && !deletedDuringRead);

	QPointer<telemetry::ux::DeviceFileLive> deleted =
	    new telemetry::ux::DeviceFileLive(nullptr, nullptr, QStringLiteral("/retirement.bin"));
	QObject::connect(deleted, &telemetry::ux::DeviceFileLive::stateChanged, &callbacks,
	                 [&] { delete deleted.data(); });
	deleted->setRunning(true);
	CHECK(!deleted);
	QPointer<telemetry::ux::DeviceFileLive> deletedPeriod =
	    new telemetry::ux::DeviceFileLive(nullptr, nullptr, QStringLiteral("/retirement.bin"));
	QObject::connect(deletedPeriod, &telemetry::ux::DeviceFileLive::stateChanged, &callbacks,
	                 [&] { delete deletedPeriod.data(); });
	deletedPeriod->setInterval(1500);
	CHECK(!deletedPeriod);
}

void liveValues(const QString& folder)
{
	using telemetry::ux::DeviceFileLive;
	using telemetry::ux::ValuesContent;
	device.value = 7;
	Peer peer{withValues.view()};
	qt::ConnectionSession session;
	DeviceFilesModel files(&session);
	CHECK(unitA.set("UNIT-A", "Bench A") && unitB.set("UNIT-B", "Bench B"));
	const auto connectTo = [&](Peer& to) {
		CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), to.listener.serverPort()));
		CHECK(await([&] {
			return session.ready() && files.available() && !files.loading() &&
			       session.identityState() != qt::ConnectionSession::IdentityState::Reading;
		}));
	};
	connectTo(peer);
	CHECK(files.fileCount() == 3 && session.deviceId() == QStringLiteral("UNIT-A"));

	DeviceFileLive live(&session, &files, QStringLiteral("/telemetry/values.bin"));
	live.setInterval(50);
	CHECK(live.interval() == DeviceFileLive::minimumPeriodMs && !live.running() && live.reads() == 0);
	std::vector<qint64> arrived;
	std::vector<QByteArray> snapshots;
	QElapsedTimer clock;
	clock.start();
	int overlapping = 0;
	QObject::connect(&live, &DeviceFileLive::snapshot, &live, [&](const QByteArray& bytes) {
		arrived.push_back(clock.elapsed());
		snapshots.push_back(bytes);
		overlapping += live.reading() ? 1 : 0;
		++device.value;
	});
	live.setRunning(true);
	const bool fiveReads = await([&] { return snapshots.size() >= 5; }, 10000);
	if (!fiveReads)
		std::fprintf(stderr, "live: %d reads, reading %d, problem '%s'\n", live.reads(), int(live.reading()),
		             qPrintable(live.problem()));
	CHECK(fiveReads);
	live.setRunning(false);
	CHECK(await([&] { return !live.reading(); }));
	const auto count = snapshots.size();
	// Every read whole, in turn, the device's newest value each time.
	ValuesContent values(snapshots.front(), descriptorBytes());
	CHECK(values.valid() && values.valueOf(valueRow(*values.fields())) == QStringLiteral("7"));
	for (std::size_t i = 1; i < count; ++i) {
		CHECK(values.update(snapshots[i]).isEmpty());
		CHECK(values.valueOf(valueRow(*values.fields())) == QString::number(7 + i));
	}
	// A read ends before the next begins, and reads start the period apart; a
	// read's own length varies by a few milliseconds, hence the allowance.
	CHECK(overlapping == 0);
	for (std::size_t i = 1; i < arrived.size(); ++i)
		CHECK(arrived[i] - arrived[i - 1] >= DeviceFileLive::minimumPeriodMs - 5);
	CHECK(live.reads() == static_cast<int>(count) && live.problem().isEmpty());
	// Stopped: no more reads.
	QElapsedTimer quiet;
	quiet.start();
	await([&] { return quiet.elapsed() > 600; }, 700);
	CHECK(snapshots.size() == count);

	// Off and on again at once, right after a read: the next read still starts
	// the period after the last one did.
	live.setRunning(true);
	CHECK(await([&] { return snapshots.size() > count; }));
	const auto restartFrom = snapshots.size();
	live.setRunning(false);
	live.setRunning(true);
	CHECK(await([&] { return snapshots.size() > restartFrom; }));
	CHECK(arrived[restartFrom] - arrived[restartFrom - 1] >= DeviceFileLive::minimumPeriodMs - 5);

	// The connection drops while running: it waits and says so; the same unit
	// back, it reads again.
	session.disconnect();
	CHECK(await([&] { return !live.reading() && live.waitingForDevice() && live.problem() == QStringLiteral("not connected"); }));
	const auto beforeReconnect = snapshots.size();
	connectTo(peer);
	CHECK(await([&] { return snapshots.size() > beforeReconnect + 1; }, 10000) && live.problem().isEmpty() &&
	      !live.waitingForDevice() && live.running());

	// Another unit of the same firmware connected in its place: Live stops and
	// names it, rather than show its values as this file's.
	Peer other{otherUnit.view()};
	session.disconnect();
	CHECK(await([&] { return !live.reading() && live.waitingForDevice(); }));
	const auto beforeOther = snapshots.size();
	connectTo(other);
	CHECK(await([&] { return !live.running(); }) && live.problem().contains(QStringLiteral("UNIT-B")) &&
	      live.problem().contains(QStringLiteral("UNIT-A")) && snapshots.size() == beforeOther);
	session.disconnect();
	CHECK(await([&] { return !live.reading(); }));

	// A unit without an identity cannot be told apart after the connection was
	// lost: Live stops instead of resuming.
	{
		Peer anonymous{anonymousUnit.view()};
		connectTo(anonymous);
		DeviceFileLive unnamed(&session, &files, QStringLiteral("/telemetry/values.bin"));
		int unnamedReads = 0;
		QObject::connect(&unnamed, &DeviceFileLive::snapshot, &unnamed, [&](const QByteArray&) { ++unnamedReads; });
		unnamed.setRunning(true);
		CHECK(await([&] { return unnamedReads >= 1; }));
		session.disconnect();
		CHECK(await([&] { return !unnamed.reading() && unnamed.waitingForDevice(); }));
		connectTo(anonymous);
		CHECK(await([&] { return !unnamed.running(); }) && unnamed.problem().contains(QStringLiteral("no identity")));
		session.disconnect();
		CHECK(await([&] { return !files.available(); }));
	}

	// A reader that goes while its read is on the way: the session finishes the
	// read, and the connection goes on working.
	connectTo(peer);
	{
		auto doomed = std::make_unique<DeviceFileLive>(&session, &files, QStringLiteral("/telemetry/values.bin"));
		doomed->setRunning(true);
		CHECK(doomed->reading());
		doomed.reset();
	}
	CHECK(snapshots.size() >= beforeOther);
	live.setRunning(true);
	const auto beforeAfterOrphan = snapshots.size();
	CHECK(await([&] { return snapshots.size() > beforeAfterOrphan; }) && live.problem().isEmpty());
	live.setRunning(false);
	CHECK(await([&] { return !live.reading(); }));

	// Through the viewer: the descriptor is the connected device's (none on
	// disk beside the file), and the content's live reader reads its path.
	const auto local = folder + QStringLiteral("/live/values.bin");
	QDir().mkpath(QFileInfo(local).absolutePath());
	{
		QFile file(local);
		CHECK(file.open(QIODevice::WriteOnly) && file.write(snapshots.back()) == snapshots.back().size());
	}
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	telemetry::ux::connectTelemetryDevice(open, &session, &files, [] { return QStringList{}; });
	// Read from the device, as a user's tab is: a copy opened from disk has no Live.
	open.reading(local, QStringLiteral("/telemetry/values.bin"));
	auto* content = open.contentFor(local);
	content->finishReading(true, {});
	auto* shown = qobject_cast<ValuesContent*>(content->decoded());
	CHECK(shown && shown->valid());
	auto* reader = qobject_cast<DeviceFileLive*>(content->live());
	CHECK(reader && reader->devicePath() == QStringLiteral("/telemetry/values.bin") && content->live() == reader);
	int fromViewer = 0;
	QObject::connect(reader, &DeviceFileLive::snapshot, reader, [&](const QByteArray& bytes) {
		fromViewer += shown->update(bytes).isEmpty() ? 1 : 0;
	});
	reader->setRunning(true);
	CHECK(await([&] { return fromViewer >= 2; }));
	reader->setRunning(false);
	CHECK(await([&] { return !reader->reading(); }));
	// A file from disk has nothing to read again.
	open.open(folder + QStringLiteral("/loose/values.bin"));
	CHECK(open.contentFor(folder + QStringLiteral("/loose/values.bin"))->live() == nullptr);
	// Close while a real read is in flight: logical Live stops before the row
	// is removed, and destruction hands the accepted request to its Orphan.
	QPointer<DeviceFileLive> closingReader(reader);
	QPointer<telemetry::ux::FileContent> closingContent(content);
	bool stoppedBeforeRemove = false;
	const auto closingRemoval = QObject::connect(&open, &QAbstractItemModel::rowsAboutToBeRemoved, &open,
	                 [&](const QModelIndex&, int, int) { stoppedBeforeRemove = closingReader && !closingReader->running(); });
	reader->setRunning(true);
	CHECK(await([&] { return reader->reading(); }));
	const auto beforeClose = fromViewer;
	open.close(open.rowOf(local));
	CHECK(stoppedBeforeRemove && closingReader && !closingReader->running());
	QObject::disconnect(closingRemoval);
	QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
	CHECK(!closingReader && !closingContent);
	CHECK(await([&] { return !session.busy(); }));
	CHECK(session.ready() && files.available() && !session.recoveryRequired());
	const auto afterDrain = fromViewer;
	QElapsedTimer stoppedFor;
	stoppedFor.start();
	CHECK(await([&] { return stoppedFor.elapsed() >= 2 * DeviceFileLive::minimumPeriodMs; }));
	CHECK(fromViewer == afterDrain && afterDrain <= beforeClose + 1 && !session.busy());
	// Public direct receivers may close a reader at either state or snapshot
	// publication. No continuation may touch it or schedule another read.
	QObject lifetimeCallbacks;
	QPointer<DeviceFileLive> deletedAtBegin =
	    new DeviceFileLive(&session, &files, QStringLiteral("/telemetry/values.bin"));
	bool begun = false;
	QObject::connect(deletedAtBegin, &DeviceFileLive::stateChanged, &lifetimeCallbacks, [&] {
		if (deletedAtBegin && deletedAtBegin->reading()) {
			begun = true;
			delete deletedAtBegin.data();
		}
	});
	deletedAtBegin->setRunning(true);
	const bool deletedOnBegin = await([&] { return begun && !deletedAtBegin; });
	const bool idleAfterBegin = await([&] { return !session.busy(); });
	if (!deletedOnBegin || !idleAfterBegin)
		std::fprintf(stderr, "retirement begin: begun=%d deleted=%d idle=%d ready=%d files=%d loading=%d count=%d problem=%s\n",
		             begun, !deletedAtBegin, idleAfterBegin, session.ready(), session.filesSupported(), files.loading(),
		             files.fileCount(), deletedAtBegin ? qPrintable(deletedAtBegin->problem()) : "<deleted>");
	CHECK(deletedOnBegin && idleAfterBegin);

	QPointer<DeviceFileLive> deletedAtSnapshot =
	    new DeviceFileLive(&session, &files, QStringLiteral("/telemetry/values.bin"));
	unsigned snapshotCallbacks = 0;
	QObject::connect(deletedAtSnapshot, &DeviceFileLive::snapshot, &lifetimeCallbacks, [&](const QByteArray&) {
		++snapshotCallbacks;
		delete deletedAtSnapshot.data();
	});
	deletedAtSnapshot->setRunning(true);
	CHECK(await([&] { return !deletedAtSnapshot; }) && snapshotCallbacks == 1 && !session.busy());

	QPointer<DeviceFileLive> deletedAtComplete =
	    new DeviceFileLive(&session, &files, QStringLiteral("/telemetry/values.bin"));
	unsigned completedStates = 0;
	QObject::connect(deletedAtComplete, &DeviceFileLive::stateChanged, &lifetimeCallbacks, [&] {
		if (deletedAtComplete && deletedAtComplete->reads() == 1 && !deletedAtComplete->reading()) {
			++completedStates;
			delete deletedAtComplete.data();
		}
	});
	deletedAtComplete->setRunning(true);
	CHECK(await([&] { return !deletedAtComplete; }) && completedStates == 1 && !session.busy());
	QElapsedTimer noContinuation;
	noContinuation.start();
	CHECK(await([&] { return noContinuation.elapsed() >= 2 * DeviceFileLive::minimumPeriodMs; }));
	CHECK(snapshotCallbacks == 1 && completedStates == 1 && !session.busy());
	session.disconnect();
	device.value = 42;
}

// JSON as a tree: the file's own key order, members made when opened and 256
// at a time, Find by name, path or value, a value copied as the file writes
// it, where a broken file is wrong, and a large file opened at once.
void jsonCodec(const QString& folder)
{
	using telemetry::ux::JsonContent;
	using telemetry::ux::JsonTreeModel;
	const auto write = [&](const QString& name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + name;
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	QByteArray list = "[";
	for (int i = 0; i < 600; ++i)
		list += (i ? ", " : "") + QByteArray::number(i);
	list += "]";
	const QByteArray text = "\xEF\xBB\xBF{\n  \"zeta\": 1,\n  \"alpha\": {\"b\": [1, 2.50, \"x\\ny\"], \"a\": null},\n"
	                        "  \"list\": " + list + ",\n  \"flag\": true,\n  \"u\": \"caf\\u00e9\"\n}\n";
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	const auto local = write(QStringLiteral("settings.json"), text);
	open.open(local, QStringLiteral("/cfg/settings.json"));
	auto* content = open.contentFor(local);
	CHECK(content && content->codecName() == QStringLiteral("JSON") &&
	      content->codecView().toString().endsWith(QStringLiteral("JsonView.qml")));
	auto* json = qobject_cast<JsonContent*>(content->decoded());
	CHECK(json && json->valid() && json->summary() == QStringLiteral("object, 5 keys") && json->regions().size() == 5);
	auto* nodes = json->nodes();
	const auto name = [&](const QModelIndex& index) { return nodes->data(index).toString(); };
	const auto value = [&](const QModelIndex& index) { return nodes->data(index, JsonTreeModel::ValueRole).toString(); };
	const auto type = [&](const QModelIndex& index) { return nodes->data(index, JsonTreeModel::TypeRole).toString(); };
	// The file's order, not the alphabet's.
	CHECK(nodes->rowCount() == 5 && name(nodes->index(0, 0)) == QStringLiteral("zeta") &&
	      name(nodes->index(1, 0)) == QStringLiteral("alpha") && name(nodes->index(4, 0)) == QStringLiteral("u"));
	const auto alpha = nodes->index(1, 0);
	CHECK(type(alpha) == QStringLiteral("object, 2 keys") && value(alpha) == QStringLiteral("{b: […], a: null}") &&
	      nodes->rowCount(alpha) == 0 && nodes->hasChildren(alpha) && nodes->canFetchMore(alpha));
	CHECK(value(nodes->index(0, 0)) == QStringLiteral("1") &&
	      nodes->data(nodes->index(0, 0), JsonTreeModel::NumericRole).toBool());
	// Copied as the file writes it; a string's value without its quotes or escapes.
	CHECK(json->jsonOf(alpha) == QStringLiteral("{\"b\": [1, 2.50, \"x\\ny\"], \"a\": null}"));
	CHECK(json->valueOf(nodes->index(4, 0)) == QStringLiteral("café") &&
	      value(nodes->index(4, 0)) == QStringLiteral("\"caf\\u00e9\"") && json->valueOf(alpha).isEmpty());
	nodes->fetchMore(alpha);
	const auto b = nodes->index(0, 0, alpha);
	CHECK(nodes->rowCount(alpha) == 2 && json->pathOf(b) == QStringLiteral("alpha.b") && type(b) == QStringLiteral("array, 3 items"));
	nodes->fetchMore(b);
	CHECK(value(nodes->index(1, 0, b)) == QStringLiteral("2.50") && json->valueOf(nodes->index(2, 0, b)) == QStringLiteral("x\ny") &&
	      json->pathOf(nodes->index(2, 0, b)) == QStringLiteral("alpha.b[2]"));
	// A long array: ranges of 256, as Eclipse shows one.
	const auto listIndex = [&] { return nodes->index(2, 0); };
	const auto listRange = [&](int row) { return nodes->index(row, 0, listIndex()); };
	CHECK(type(listIndex()) == QStringLiteral("array, 600 items"));
	nodes->fetchMore(listIndex());
	CHECK(nodes->rowCount(listIndex()) == 3 && name(listRange(1)) == QStringLiteral("[256 … 511]") &&
	      type(listRange(2)) == QStringLiteral("88 items") && json->pathOf(listRange(1)).isEmpty() &&
	      json->valueOf(listRange(1)).isEmpty());
	// A range copied as JSON: its elements as the file writes them, in brackets.
	CHECK(QJsonDocument::fromJson(json->jsonOf(listRange(1)).toUtf8()).array().size() == 256 &&
	      json->jsonOf(listRange(1)).startsWith(QStringLiteral("[256, 257")));
	nodes->fetchMore(listRange(1));
	CHECK(nodes->rowCount(listRange(1)) == 256 &&
	      json->rowOf(nodes->index(44, 0, listRange(1))) == QStringLiteral("[300]\t300\tnumber"));
	// Find by value, into rows not made: only the range on the way is made.
	CHECK(json->setFilter(QStringLiteral("599")) == 1 && !json->findLimited());
	CHECK(json->setFilter(QStringLiteral("café")) == 1);
	CHECK(json->setFilter(QStringLiteral("nothing here")) == 0 && json->setFilter(QString()) == 0);
	CHECK(nodes->rowCount(listIndex()) == 3 && nodes->rowCount(listRange(0)) == 0 && nodes->rowCount(listRange(2)) == 88);
	CHECK(json->jsonOfAll() == QString::fromUtf8(text.mid(3)));

	// An object of many keys: ranges named by their first and last key.
	QByteArray keys = "{";
	for (int i = 0; i < 300; ++i)
		keys += (i ? ", " : "") + QByteArrayLiteral("\"k") + QByteArray::number(1000 + i) + "\": " + QByteArray::number(i);
	keys += "}";
	JsonContent keyed(keys);
	CHECK(keyed.valid() && keyed.nodes()->rowCount() == 2);
	const auto keysRange = keyed.nodes()->index(1, 0);
	CHECK(keyed.nodes()->data(keysRange).toString() == QStringLiteral("[256 … 299]") &&
	      keyed.nodes()->data(keysRange, JsonTreeModel::ValueRole).toString() == QStringLiteral("k1256 … k1299") &&
	      keyed.nodes()->data(keysRange, JsonTreeModel::TypeRole).toString() == QStringLiteral("44 keys"));
	CHECK(QJsonDocument::fromJson(keyed.jsonOf(keysRange).toUtf8()).object().size() == 44);
	// More than 65 536 keys: ranges of ranges, each named by its own first and last key.
	{
		QByteArray huge = "{";
		for (int i = 0; i < 66000; ++i)
			huge += (i ? "," : "") + QByteArrayLiteral("\"k") + QByteArray::number(100000 + i) + "\":" + QByteArray::number(i);
		huge += "}";
		JsonContent hugeObject(huge);
		CHECK(hugeObject.valid() && hugeObject.nodes()->rowCount() == 2);
		const auto top = hugeObject.nodes()->index(0, 0);
		CHECK(hugeObject.nodes()->data(top, JsonTreeModel::ValueRole).toString() == QStringLiteral("k100000 … k165535"));
		hugeObject.nodes()->fetchMore(top);
		const auto second = hugeObject.nodes()->index(1, 0, top);
		CHECK(hugeObject.nodes()->rowCount(top) == 256 &&
		      hugeObject.nodes()->data(second).toString() == QStringLiteral("[256 … 511]") &&
		      hugeObject.nodes()->data(second, JsonTreeModel::ValueRole).toString() == QStringLiteral("k100256 … k100511"));
		hugeObject.nodes()->fetchMore(second);
		CHECK(hugeObject.nodes()->data(hugeObject.nodes()->index(0, 0, second)).toString() == QStringLiteral("k100256"));
	}
	keyed.nodes()->fetchMore(keysRange);
	CHECK(keyed.nodes()->rowCount(keysRange) == 44 &&
	      keyed.nodes()->data(keyed.nodes()->index(0, 0, keysRange)).toString() == QStringLiteral("k1256") &&
	      keyed.pathOf(keyed.nodes()->index(43, 0, keysRange)) == QStringLiteral("k1299"));

	// Broken: where, as a person counts; the file stays text.
	const auto broken = write(QStringLiteral("broken.json"), "{\n  \"a\": ,\n}");
	open.open(broken, QStringLiteral("/cfg/broken.json"));
	auto* refused = open.contentFor(broken);
	CHECK(refused && !refused->decoded() && refused->codecProblem().startsWith(QStringLiteral("Not a valid JSON file:")) &&
	      refused->codecProblem().contains(QStringLiteral("line 2")) && refused->textual());
	// No extension: its first bytes decide; a .txt that begins with "{" stays text.
	const auto bare = write(QStringLiteral("state"), "[1, 2]");
	open.open(bare);
	CHECK(open.contentFor(bare)->codecName() == QStringLiteral("JSON"));
	const auto notes = write(QStringLiteral("notes.txt"), "{ not json at all");
	open.open(notes);
	CHECK(open.contentFor(notes)->codecName().isEmpty() && open.contentFor(notes)->codecProblem().isEmpty());
	// A log without an extension that begins with "[": only a guess, so it is
	// text with no word of JSON.
	const auto log = write(QStringLiteral("log"), "[INFO] start\n[INFO] ready\n");
	open.open(log);
	CHECK(open.contentFor(log)->codecName().isEmpty() && open.contentFor(log)->codecProblem().isEmpty() &&
	      open.contentFor(log)->textual());

	// Escapes as Qt reads them: a quote and a backslash in a key, a surrogate pair, "\/".
	JsonContent escaped(QByteArrayLiteral("{\"k\\\"ey\\\\\": \"\\ud83d\\ude00\", \"slash\": \"a\\/b\"}"));
	CHECK(escaped.valid() && escaped.nodes()->rowCount() == 2);
	const auto first = escaped.nodes()->index(0, 0);
	CHECK(escaped.nodes()->data(first).toString() == QStringLiteral("k\"ey\\") &&
	      escaped.valueOf(first) == QString::fromUtf8("\xF0\x9F\x98\x80") &&
	      escaped.valueOf(escaped.nodes()->index(1, 0)) == QStringLiteral("a/b"));

	// About 10 MB: open at once, find within bounds.
	QByteArray big = "[";
	for (int i = 0; i < 160000; ++i)
		big += (i ? ",\n" : "") + QByteArrayLiteral("{\"id\": ") + QByteArray::number(i) +
		       QByteArrayLiteral(", \"name\": \"item ") + QByteArray::number(i) +
		       QByteArrayLiteral("\", \"samples\": [1.5, 2.5, 3.5]}");
	big += "]";
	QElapsedTimer clock;
	clock.start();
	JsonContent large(big);
	const auto openMs = clock.elapsed();
	// 160 000 items: three ranges of 65 536, each of ranges of 256.
	CHECK(large.valid() && large.summary() == QStringLiteral("array, 160000 items") && large.nodes()->rowCount() == 3 &&
	      large.nodes()->data(large.nodes()->index(2, 0)).toString() == QStringLiteral("[131072 … 159999]"));
	// At the very end: only the ranges on the way are made, so it is reached.
	clock.restart();
	const auto found = large.setFilter(QStringLiteral("item 159999"));
	const auto findMs = clock.elapsed();
	CHECK(found == 1 && !large.findLimited());
	CHECK(large.setFilter(QString()) == 0);
	clock.restart();
	const auto many = large.setFilter(QStringLiteral("samples"));
	const auto manyMs = clock.elapsed();
	CHECK(many > 0 && large.findLimited());
	std::printf("json %lld bytes: open %lld ms, find one at the very end %lld ms, find many %lld ms\n",
	            static_cast<long long>(big.size()), static_cast<long long>(openMs), static_cast<long long>(findMs),
	            static_cast<long long>(manyMs));
	CHECK(openMs < 2000 && findMs < 5000 && manyMs < 5000);
}

// The read-many and batch capability records: every field in words, the
// descriptor they bind to, their regions, and a record this program cannot read.
void capabilityCodec(const QString& folder)
{
	using telemetry::ux::CapabilityContent;
	namespace readMany = telemetry::protocol::encoded::read_many;
	namespace batch = telemetry::protocol::encoded::batch;
	const auto write = [&](const QString& name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + name;
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	std::array<std::byte, readMany::capabilityBytes> trm{};
	CHECK(readMany::writeCapability(trm, readMany::Capability{0x1234abcdu, descriptor.fingerprint(), 32, 130, 514}).status ==
	      telemetry::protocol::encoded::Status::Ok);
	std::array<std::byte, batch::capabilityBytes> tbm{};
	CHECK(batch::writeCapability(tbm, batch::Capability{7, descriptor.fingerprint() ^ 1, 16, 4096, 8192}).status ==
	      telemetry::protocol::encoded::Status::Ok);
	telemetry::ux::OpenFiles open;
	telemetry::ux::installTelemetryCodecs(open);
	telemetry::ux::FileCodecContext context;
	context.connectedFingerprint = [](quint64& fingerprint) {
		fingerprint = descriptor.fingerprint();
		return true;
	};
	open.setContext(context);

	const auto readManyFile = write(QStringLiteral("read-many.bin"), bytesOf(trm));
	open.open(readManyFile, QStringLiteral("/telemetry/read-many.bin"));
	auto* content = open.contentFor(readManyFile);
	CHECK(content && content->codecName() == QStringLiteral("Capability") &&
	      content->codecView().toString().endsWith(QStringLiteral("CapabilityView.qml")));
	auto* record = qobject_cast<CapabilityContent*>(content->decoded());
	CHECK(record && record->valid() && record->kind() == QStringLiteral("Read many") &&
	      record->binding() == QStringLiteral("connected") && record->regions().size() == 9);
	const auto fields = record->fields();
	const auto fieldAt = [&](int i, const char* key) { return fields.at(i).toMap().value(QLatin1String(key)); };
	CHECK(fields.size() == 5 && fieldAt(0, "value").toString() == QStringLiteral("32") && fieldAt(0, "meaning").toString() == QStringLiteral("the protocol's maximum") &&
	      fieldAt(1, "value").toString() == QStringLiteral("130 bytes") &&
	      fieldAt(2, "value").toString() == QStringLiteral("514 bytes") &&
	      fieldAt(3, "value").toString() == QStringLiteral("0x1234ABCD") && !fieldAt(4, "warn").toBool());
	CHECK(record->text().contains(QStringLiteral("Most items in a request\t32")));

	// A batch record bound to another descriptor: said, in the warning colour.
	const auto batchFile = write(QStringLiteral("batch.bin"), bytesOf(tbm));
	open.open(batchFile, QStringLiteral("/telemetry/batch.bin"));
	auto* other = qobject_cast<CapabilityContent*>(open.contentFor(batchFile)->decoded());
	CHECK(other && other->kind() == QStringLiteral("Batch") && other->binding() == QStringLiteral("other") &&
	      other->fields().at(4).toMap().value(QStringLiteral("warn")).toBool() &&
	      other->fields().at(2).toMap().value(QStringLiteral("value")).toString() == QStringLiteral("8192 bytes"));
	// Below the protocol's ceiling: how far, with the unit.
	CHECK(other->fields().at(1).toMap().value(QStringLiteral("meaning")).toString() ==
	      QStringLiteral("the protocol allows up to 65535 bytes"));

	// A version this program does not read: why, and the file stays hex.
	auto wrong = bytesOf(trm);
	wrong[4] = 2;
	const auto wrongFile = write(QStringLiteral("read-many-2.bin"), wrong);
	open.open(wrongFile, QStringLiteral("/telemetry/read-many.bin"));
	auto* refused = open.contentFor(wrongFile);
	CHECK(refused && !refused->decoded() &&
	      refused->codecProblem().startsWith(QStringLiteral("Not a valid Capability file:")) &&
	      refused->format() == QStringLiteral("Binary"));
}

// Editing a file's bytes: off until asked; overwritten, never resized; the
// bytes that differ from the copy on disk counted (a byte written back to its
// value is not); one step to undo; Save writes through a temporary file and
// reads text, table and codec again; a copy elsewhere; Discard; Reload drops
// the edits; OpenFiles names what is not saved, saves or discards it all.
void fileEditing(const QString& folder)
{
	using telemetry::ux::FileContent;
	const auto write = [&](const QString& name, const QByteArray& bytes) {
		const auto path = folder + QLatin1Char('/') + name;
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(bytes) == bytes.size());
		return path;
	};
	const auto onDisk = [](const QString& path) {
		QFile file(path);
		return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
	};
	const auto path = write(QStringLiteral("edit.bin"), QByteArray("AB\x01" "DEFGH", 8));
	FileContent content;
	content.setLocalFile(path);
	CHECK(content.loaded() && !content.textual() && !content.editing() && !content.modified());
	CHECK(!content.overwrite(0, "X"));
	content.setEditing(true);
	CHECK(content.editing() && content.overwrite(0, "X", true) && content.isEdited(0) && content.editedBytes() == 1);
	CHECK(content.overwrite(1, "Y", true) && content.editedBytes() == 2);
	content.history()->undo();
	CHECK(content.bytes() == QByteArray("AB\x01" "DEFGH", 8) && !content.modified() && content.history()->canRedo());
	content.history()->redo();
	CHECK(content.bytes().startsWith("XY") && content.editedBytes() == 2);
	// Undo and Redo with editing off too: a toolbar offers them then.
	content.setEditing(false);
	content.history()->undo();
	CHECK(!content.modified() && content.history()->canRedo());
	content.history()->redo();
	CHECK(content.editedBytes() == 2);
	content.setEditing(true);
	// Written back to its value: no longer a change.
	CHECK(content.overwrite(1, "B") && content.editedBytes() == 1 && !content.isEdited(1));
	// Past the end is cut, never added; outside the file nothing is written.
	CHECK(content.overwrite(6, "123") && content.bytes().size() == 8 && content.bytes().mid(6) == "12");
	CHECK(!content.overwrite(8, "Z") && !content.overwrite(-1, "Z"));
	// Text now: Save writes it and reads it again as text.
	CHECK(content.overwrite(2, "C") && content.save().isEmpty() && !content.modified() && content.textual() &&
	      onDisk(path) == QByteArray("XBCDEF12"));
	// Typed after a save: a step of its own, so one Undo keeps what was saved.
	CHECK(content.overwrite(3, "Q", true));
	content.history()->undo();
	CHECK(!content.modified() && content.bytes() == QByteArray("XBCDEF12"));
	// Undo past the save: a change again, against what was saved.
	content.history()->undo();
	CHECK(content.modified() && content.isEdited(2));
	content.discard();
	CHECK(!content.modified() && !content.history()->canUndo() && content.bytes() == QByteArray("XBCDEF12"));
	// Several places as one step (Replace all): heard of once, cut at the
	// file's end, undone at once; nothing without editing.
	{
		const auto runsPath = write(QStringLiteral("runs.bin"), QByteArray("ABCDEFGH"));
		FileContent runs;
		runs.setLocalFile(runsPath);
		runs.setEditing(true);
		int heard = 0;
		QObject::connect(&runs, &FileContent::bytesEdited, &runs, [&] { ++heard; });
		CHECK(runs.overwriteRuns({{0, QByteArray("x")}, {4, QByteArray("yz")}, {7, QByteArray("12")}, {99, QByteArray("Q")}},
		                         QStringLiteral("Replace")));
		CHECK(heard == 1 && runs.bytes() == QByteArray("xBCDyzG1") && runs.editedBytes() == 4);
		runs.history()->undo();
		CHECK(heard == 2 && runs.bytes() == QByteArray("ABCDEFGH") && !runs.modified());
		runs.setEditing(false);
		CHECK(!runs.overwriteRuns({{0, QByteArray("x")}}, QString()) && runs.bytes() == QByteArray("ABCDEFGH"));
	}
	// A copy elsewhere: this one keeps its edits.
	CHECK(content.overwrite(0, "Q"));
	const auto copy = folder + QStringLiteral("/edit-copy.bin");
	CHECK(content.saveCopyAs(QUrl::fromLocalFile(copy)).isEmpty() && onDisk(copy) == QByteArray("QBCDEF12") &&
	      content.modified() && onDisk(path) == QByteArray("XBCDEF12"));
	// Reload: the copy on disk again, editing off, nothing to undo.
	content.reload();
	CHECK(!content.modified() && !content.editing() && !content.history()->canUndo() && content.bytes() == QByteArray("XBCDEF12"));

	telemetry::ux::OpenFiles open;
	const auto first = write(QStringLiteral("first.bin"), "11111111");
	const auto second = write(QStringLiteral("second.bin"), "22222222");
	open.open(first);
	open.open(second);
	open.contentFor(first)->setEditing(true);
	open.contentFor(second)->setEditing(true);
	open.contentFor(first)->overwrite(0, "A");
	CHECK(open.modifiedNames() == QStringList{QStringLiteral("first.bin")});
	open.contentFor(second)->overwrite(0, "B");
	CHECK(open.modifiedNames().size() == 2 && open.saveAll().isEmpty() && open.modifiedNames().isEmpty() &&
	      onDisk(first) == QByteArray("A1111111") && onDisk(second) == QByteArray("B2222222"));
	open.contentFor(first)->overwrite(1, "C");
	// Opened again, or read again from a device, a file keeps its edits: the host asks first.
	open.open(first);
	CHECK(open.contentFor(first)->modified() && open.contentFor(first)->bytes() == QByteArray("AC111111"));
	CHECK(open.reading(first, QString()) == open.rowOf(first) && open.contentFor(first)->modified() &&
	      !open.contentFor(first)->loading());
	open.discardAll();
	CHECK(open.modifiedNames().isEmpty() && open.contentFor(first)->bytes() == QByteArray("A1111111"));
	// Those that a question named, and no other that has edits by then.
	open.contentFor(first)->overwrite(1, "D");
	const auto named = open.modifiedFiles();
	open.contentFor(second)->overwrite(1, "E");
	CHECK(named == QStringList{first} && open.modifiedFiles() == QStringList({first, second}));
	open.discardFiles(named);
	CHECK(open.modifiedFiles() == QStringList{second} && open.contentFor(second)->bytes() == QByteArray("BE222222"));
	open.contentFor(first)->overwrite(1, "F");
	CHECK(open.saveFiles({first, folder + QStringLiteral("/not open")}).isEmpty() && onDisk(first) == QByteArray("AF111111") && onDisk(second) == QByteArray("B2222222"));
	// Another program wrote there: neither save goes over it, until it is said of these very bytes.
	CHECK(write(QStringLiteral("second.bin"), "theirs") == second && !open.saveAll().isEmpty() && open.contentFor(second)->otherOnDisk() && onDisk(second) == QByteArray("theirs"));
	CHECK(write(QStringLiteral("second.bin"), "newer") == second && !open.contentFor(second)->saveOver().isEmpty() && onDisk(second) == QByteArray("newer"));
	CHECK(open.contentFor(second)->saveOver().isEmpty() && !open.contentFor(second)->otherOnDisk() && !open.contentFor(second)->modified() && onDisk(second) == QByteArray("BE222222"));
	// Without a refusal before it nothing is agreed. What is there already, and what is there no more, stand in nobody's way.
	open.contentFor(second)->overwrite(2, "G");
	CHECK(write(QStringLiteral("second.bin"), "BEG22222") == second && open.contentFor(second)->save().isEmpty());
	open.contentFor(second)->overwrite(2, "H");
	CHECK(write(QStringLiteral("second.bin"), "theirs") == second && !open.contentFor(second)->saveOver().isEmpty() && onDisk(second) == QByteArray("theirs"));
	CHECK(QFile::remove(second) && open.contentFor(second)->save().isEmpty() && onDisk(second) == QByteArray("BEH22222"));

	// Edits never copy the file: the working copy parts from the one on disk
	// once, and every edit after writes in place.
	const auto large = write(QStringLiteral("large.bin"), QByteArray(4 * 1024 * 1024, '\0'));
	FileContent big;
	big.setLocalFile(large);
	big.setEditing(true);
	CHECK(big.overwrite(0, "A"));
	const auto* buffer = big.bytes().constData();
	for (int i = 1; i < 64; ++i)
		big.overwrite(i * 4096, "B");
	CHECK(big.bytes().constData() == buffer && big.editedBytes() == 64);
}

// The central Undo's property for a file's bytes (UR-1): every overwrite and
// Replace all is a step of the file's own history, named with the file, done,
// undone and redone the same - and none of it changes when the device goes,
// or comes back with another descriptor: the steps are the copy's, in memory.
// Typing on where it stopped is one step within two seconds; after a pause,
// elsewhere, or after a save, a new one.
void fileUndoKinds(const QString& folder)
{
	using telemetry::ux::FileContent;
	const auto path = folder + QStringLiteral("/kinds.bin");
	{
		QFile file(path);
		CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write("ABCDEFGH") == 8);
	}
	FileContent content;
	content.setDevicePath(QStringLiteral("/telemetry/values.bin"));
	content.setLocalFile(path);
	auto* history = content.history();
	CHECK(content.loaded() && history->limit() == 1000 && history->count() == 0 && !history->canUndo());
	qint64 now = 0;
	history->setClock([&now] { return now; });
	Peer first{withDescriptor.view()}, second{withoutDescriptor.view()};
	qt::ConnectionSession session;
	const auto leave = [&] {
		session.disconnect();
		CHECK(await([&] { return !session.ready() && !session.filesSupported(); }));
	};
	// The second device lists its files and serves no descriptor: files only.
	const auto attach = [&](Peer& peer) {
		if (session.ready() || session.filesSupported())
			leave();
		CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
		CHECK(await([&] { return session.ready() || session.filesOnly(); }));
	};
	const auto start = [&] {
		content.discard();
		content.setEditing(true);
		history->clear();
		attach(first);
		now += 10000;
	};
	const auto bytes = [&content] { return QVariant(content.bytes()); };
	const auto done = [](const QString& outcome, const QString&) { return outcome == QStringLiteral("done"); };
	std::vector<undo_kinds::Case> cases;
	const auto bytesCase = [&](const char* name, std::function<void()> act) {
		cases.push_back({QStringLiteral("file.bytes"), QString::fromLatin1(name), history, start, std::move(act), bytes,
		                 leave, [&] { attach(first); }, [&] { attach(second); }, done});
	};
	bytesCase("type a byte's two digits", [&] {
		CHECK(content.overwrite(1, QByteArray("\x01", 1), true) && content.overwrite(1, QByteArray("\x1F", 1), true));
	});
	bytesCase("paste bytes", [&] { CHECK(content.overwrite(2, QByteArray("PQ"))); });
	bytesCase("replace all", [&] {
		CHECK(content.overwriteRuns({{0, QByteArray("x")}, {4, QByteArray("yz")}}, QStringLiteral("Replace 2 places")));
	});
	const auto report = undo_kinds::run(QStringLiteral("device_files"), cases);
	CHECK(report.cases == 3 && report.disconnects == 3 && report.descriptors == 3);
	std::printf("Device files UndoKinds cases=%d disconnects=%d descriptors=%d\n", report.cases, report.disconnects,
	            report.descriptors);
	leave();

	// The words: what was done, in which file.
	start();
	CHECK(content.overwrite(2, QByteArray("PQ")) && history->undoText() == QStringLiteral("Overwrite 2 bytes in values.bin"));
	CHECK(content.overwriteRuns({{0, QByteArray("x")}, {4, QByteArray("yz")}}, QStringLiteral("Replace 2 places")) &&
	      history->undoText() == QStringLiteral("Replace 2 places in values.bin"));
	// Typing on where it stopped, within two seconds: one step that counts
	// what it holds; after a pause, a step of its own; elsewhere, too.
	start();
	CHECK(content.overwrite(0, QByteArray("1"), true) && history->undoText() == QStringLiteral("Overwrite 1 byte in values.bin"));
	now += 500;
	CHECK(content.overwrite(1, QByteArray("2"), true) && history->count() == 1 &&
	      history->undoText() == QStringLiteral("Overwrite 2 bytes in values.bin"));
	now += 2500;
	CHECK(content.overwrite(2, QByteArray("3"), true) && history->count() == 2 &&
	      history->undoText() == QStringLiteral("Overwrite 1 byte in values.bin"));
	now += 100;
	CHECK(content.overwrite(6, QByteArray("4"), true) && history->count() == 3);
	CHECK(content.save().isEmpty() && history->clean());
	now += 100;
	CHECK(content.overwrite(7, QByteArray("5"), true) && history->count() == 4 && !history->clean());
	CHECK(history->undo() && history->clean() && content.bytes() == QByteArray("123DEF4H"));
	CHECK(history->undo() && history->undo() && history->undo() && content.bytes() == QByteArray("ABCDEFGH") &&
	      !history->canUndo() && history->canRedo() && history->redoText() == QStringLiteral("Overwrite 2 bytes in values.bin"));
	// A read of the copy, Reload, or Discard: no step is left.
	content.discard();
	CHECK(history->count() == 0);
	CHECK(content.overwrite(0, QByteArray("Z")) && history->count() == 1 && content.reload() && history->count() == 0);
	// A file from disk is named by its own name.
	FileContent plain;
	plain.setLocalFile(path);
	plain.setEditing(true);
	CHECK(plain.overwrite(0, QByteArray("Q")) && plain.history()->undoText() == QStringLiteral("Overwrite 1 byte in kinds.bin"));
}

// The defects a line-by-line review of the files code found (A5b): each block
// is one finding. The expectations are soft so that one run lists every
// finding that is still present; the group fails at its end.
unsigned softFailures = 0;

void expect(const char* what, bool ok, int line)
{
	++checks;
	if (!ok) {
		++softFailures;
		std::fprintf(stderr, "FAIL (line %d): %s\n", line, what);
	}
}

#define EXPECT(what, ...) expect(what, bool(__VA_ARGS__), __LINE__)

QStringList leftovers(const QString& folder, const QString& name)
{
	return QDir(folder).entryList({name + QStringLiteral("*")}, QDir::Files);
}

void reviewFindingsOpening(const QString& folder)
{
	using State = DeviceFileTransfers::State;
	Peer peer{withDescriptor.view()};
	qt::ConnectionSession session;
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
	CHECK(await([&] { return session.ready() && session.filesSupported(); }));
	const auto large = static_cast<int>(session.discoveredPaths().indexOf(QStringLiteral("/logs/large.bin")));
	CHECK(large >= 0);
	DeviceFileTransfers transfers(&session);
	const auto cancelMidway = [&](int row) {
		const bool midway = await([&] {
			return transfers.data(transfers.index(row), DeviceFileTransfers::ReceivedRole).toULongLong() > 20000;
		}, 3000);
		EXPECT("the transfer is on its way to be cancelled", midway);
		transfers.cancel(row);
		CHECK(await([&] { return !transfers.data(transfers.index(row), DeviceFileTransfers::ActiveRole).toBool(); }));
	};

	// 2: a download cancelled midway leaves no temporary file, and Retry
	// reads it again to the end.
	const auto dir = folder + QStringLiteral("/review2");
	const auto local = dir + QStringLiteral("/retry.bin");
	auto row = transfers.download(QStringLiteral("/logs/large.bin"), large, largeBytes.size(), local);
	CHECK(row == 0);
	cancelMidway(row);
	EXPECT("2: cancelled download is Cancelled", transfers.stateAt(row) == static_cast<int>(State::Cancelled));
	EXPECT("2: no temporary file stays after Cancel", leftovers(dir, QStringLiteral("retry.bin")).isEmpty());
	EXPECT("2: Retry of a cancelled download is accepted", transfers.retry(row));
	CHECK(await([&] { return !transfers.data(transfers.index(row), DeviceFileTransfers::ActiveRole).toBool(); }));
	EXPECT("2: Retry saves the whole file", transfers.stateAt(row) == static_cast<int>(State::Saved) &&
	                                        sameBytes(local, largeBytes));
	EXPECT("2: only the file stays", leftovers(dir, QStringLiteral("retry.bin")) == QStringList{QStringLiteral("retry.bin")});
	transfers.clearFinished();

	// 3: a failed read for the viewer, retried, shows its progress and then
	// the file in its tab, and the row stays until then.
	telemetry::ux::OpenFiles open;
	const auto opened = folder + QStringLiteral("/review3/opened.bin");
	row = transfers.openIn(&open, QStringLiteral("/logs/large.bin"), large, largeBytes.size(), opened);
	CHECK(row == 0);
	auto* content = open.contentFor(opened);
	CHECK(content);
	cancelMidway(row);
	EXPECT("3: the tab says the file could not be read", !content->loading() && !content->problem().isEmpty());
	EXPECT("3: Retry of an opening read is accepted", transfers.retry(row));
	EXPECT("3: the tab reads again", content->loading() && content->problem().isEmpty());
	CHECK(await([&] { return !content->loading(); }));
	EXPECT("3: the tab shows the file", content->loaded() && content->size() == largeBytes.size() &&
	                                     content->problem().isEmpty());
	EXPECT("3: the row has left after the tab showed the file", transfers.rowCount() == 0);
	// A retry that fails again tells the tab again.
	row = transfers.openIn(&open, QStringLiteral("/logs/large.bin"), large, largeBytes.size(),
	                       folder + QStringLiteral("/review3/twice.bin"));
	auto* twice = open.contentFor(folder + QStringLiteral("/review3/twice.bin"));
	CHECK(twice);
	cancelMidway(row);
	CHECK(transfers.retry(row));
	cancelMidway(row);
	EXPECT("3: a second failure reaches the tab", !twice->loading() && !twice->problem().isEmpty());
	session.disconnect();
}

void reviewFindingsSession(const QString& folder)
{
	using State = DeviceFileTransfers::State;
	using Outcome = DeviceFileTransfers::Outcome;
	using telemetry::ux::DeviceBytes;
	// 4: the session destroyed before the transfers model, in the middle of a download.
	{
		Peer peer{withDescriptor.view()};
		auto* session = new qt::ConnectionSession;
		CHECK(session->connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
		CHECK(await([&] { return session->ready() && session->filesSupported(); }));
		const auto large = static_cast<int>(session->discoveredPaths().indexOf(QStringLiteral("/logs/large.bin")));
		DeviceFileTransfers transfers(session);
		const auto dir = folder + QStringLiteral("/review4");
		const auto row = transfers.download(QStringLiteral("/logs/large.bin"), large, largeBytes.size(),
		                                    dir + QStringLiteral("/gone.bin"));
		CHECK(row == 0);
		bool deleted = false;
		QObject::connect(&transfers, &QAbstractItemModel::dataChanged, &transfers, [&] {
			if (!deleted && transfers.data(transfers.index(row), DeviceFileTransfers::ReceivedRole).toULongLong() > 20000) {
				deleted = true;
				delete session;
			}
		});
		CHECK(await([&] { return deleted; }));
		// The session's destructor lets the loop run while it drains, so a
		// transfer may finish there; what must hold is that nothing is left
		// running, nothing is submitted through the gone session (a crash, or
		// ASan in CI) and no temporary file stays.
		EXPECT("4: the transfer ends when the session has gone",
		       await([&] { return transfers.activeCount() == 0; }, 5000));
		const auto state = transfers.stateAt(row);
		EXPECT("4: it is Saved or Failed, never left running", state == static_cast<int>(State::Saved) ||
		                                                       state == static_cast<int>(State::Failed));
		EXPECT("4: no temporary file stays", leftovers(dir, QStringLiteral("gone.bin")).size() <=
		                                        (state == static_cast<int>(State::Saved) ? 1 : 0));
	}

	// 5 and 6: an upload cut by the session at Verify; one cancelled while its WRITE is on its way.
	Peer peer{writable.view()};
	const auto device = folder + QStringLiteral("/review5/Writable [9]");
	const auto prepare = [&](qt::ConnectionSession& session, DeviceFileTransfers& transfers) {
		CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
		CHECK(await([&] { return session.ready() && session.filesSupported(); }));
		transfers.setKeepDeviceBytes(true);
		const auto local = DeviceFileTransfers::localPathFor(device, QStringLiteral("/cfg/kept.bin"));
		QDir().mkpath(QFileInfo(local).absolutePath());
		keptStore.bytes.fill(std::byte{'a'});
		{
			QFile file(local);
			CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(QByteArray(16, 'a')) == 16);
		}
		CHECK(DeviceBytes::keep(device, local, QStringLiteral("/cfg/kept.bin"), QDateTime::currentDateTime()).isEmpty());
		{
			QFile file(local);
			CHECK(file.open(QIODevice::WriteOnly | QIODevice::Truncate) && file.write(QByteArray(16, 'b')) == 16);
		}
		return local;
	};
	const auto stepOf = [](DeviceFileTransfers& transfers, int row) {
		return static_cast<DeviceFileTransfers::Step>(
		    transfers.data(transfers.index(row), DeviceFileTransfers::StepRole).toInt());
	};
	{
		auto* session = new qt::ConnectionSession;
		DeviceFileTransfers transfers(session);
		const auto local = prepare(*session, transfers);
		const auto index = static_cast<int>(session->discoveredPaths().indexOf(QStringLiteral("/cfg/kept.bin")));
		bool deleted = false;
		QObject::connect(&transfers, &QAbstractItemModel::dataChanged, &transfers, [&] {
			if (!deleted && transfers.rowCount() > 0 && stepOf(transfers, 0) == DeviceFileTransfers::Step::Verify) {
				deleted = true;
				delete session;
			}
		});
		const auto row = transfers.upload(QStringLiteral("/cfg/kept.bin"), index, local, device);
		CHECK(row == 0);
		CHECK(await([&] { return deleted; }));
		CHECK(await([&] { return transfers.activeCount() == 0; }, 5000));
		const auto text = transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString();
		EXPECT("5: written whole, cut at Verify, it is Written", transfers.stateAt(row) == static_cast<int>(State::Written));
		EXPECT("5: and not checked, not Partial", transfers.outcomeAt(row) == static_cast<int>(Outcome::NotChecked));
		EXPECT("5: the words say so", text.startsWith(QStringLiteral("Written · not checked")));
	}
	{
		qt::ConnectionSession session;
		DeviceFileTransfers transfers(&session);
		const auto local = prepare(session, transfers);
		const auto index = static_cast<int>(session.discoveredPaths().indexOf(QStringLiteral("/cfg/kept.bin")));
		bool cancelled = false;
		// The cancel comes as the WRITE reaches the device: it is on its way and is never cancelled.
		keptStore.onWrite = [&] {
			if (!cancelled) {
				cancelled = true;
				transfers.cancel(0);
			}
		};
		const auto row = transfers.upload(QStringLiteral("/cfg/kept.bin"), index, local, device);
		CHECK(row == 0);
		CHECK(await([&] { return transfers.activeCount() == 0; }, 5000));
		const auto text = transfers.data(transfers.index(row), DeviceFileTransfers::ResultRole).toString();
		keptStore.onWrite = nullptr;
		std::fprintf(stderr, "review 6: '%s'\n", qPrintable(text));
		EXPECT("6: the cancel came while the WRITE was on its way", cancelled);
		EXPECT("6: written, not checked", transfers.stateAt(row) == static_cast<int>(State::Written) &&
		                                   transfers.outcomeAt(row) == static_cast<int>(Outcome::NotChecked));
		EXPECT("6: the sentence has its reason", !text.trimmed().endsWith(QLatin1Char(':')) &&
		                                         text.contains(QStringLiteral("may be lost")));
		session.disconnect();
	}
}

void reviewFindingsNames(const QString& folder)
{
	using telemetry::ux::DeviceBytes;
	const auto device = folder + QStringLiteral("/review8/Dev [1]");
	// 8: a name that begins with two dots is a name, kept and written back like any.
	const auto dots = DeviceFileTransfers::localPathFor(device, QStringLiteral("/..cfg"));
	EXPECT("8: /..cfg lands inside the folder", dots == device + QStringLiteral("/..cfg"));
	QDir().mkpath(device);
	{
		QFile file(dots);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
	}
	EXPECT("8: its bytes are kept", DeviceBytes::keep(device, dots, QStringLiteral("/..cfg"), QDateTime::currentDateTime())
	                                    .isEmpty());
	const auto inFolder = DeviceFileTransfers::localPathFor(device, QStringLiteral("/..old/x"));
	QDir().mkpath(QFileInfo(inFolder).absolutePath());
	{
		QFile file(inFolder);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("y") == 1);
	}
	EXPECT("8: so is a file in a folder named so", DeviceBytes::keep(device, inFolder, QStringLiteral("/..old/x"),
	                                                                 QDateTime::currentDateTime())
	                                                   .isEmpty());
	// A copy that is outside is still refused.
	EXPECT("8: a copy outside is refused",
	       !DeviceBytes::keep(device, folder + QStringLiteral("/review8/outside"), QStringLiteral("/o"),
	                          QDateTime::currentDateTime())
	            .isEmpty());
	// 9: the device's names never choose the program's own folder.
	for (const auto* path : {"/.device-bytes/telemetry/descriptor.bin.json", "/.DEVICE-BYTES/x"}) {
		const auto mapped = DeviceFileTransfers::localPathFor(device, QString::fromLatin1(path));
		const auto first = QDir(device).relativeFilePath(mapped).section(QLatin1Char('/'), 0, 0);
		EXPECT("9: not inside the records folder", first.compare(DeviceBytes::folderName(), Qt::CaseInsensitive) != 0 &&
		                                          !mapped.isEmpty());
	}
}

void reviewFindingsLive()
{
	using telemetry::ux::FileContent;
	using telemetry::ux::OpenFiles;
	// 1: Live reads the connected device's file; a copy opened from disk is not it.
	OpenFiles open;
	int made = 0;
	open.setLiveFactory([&](const QString&, QObject* parent) -> QObject* {
		++made;
		return new QObject(parent);
	});
	QTemporaryDir dir;
	CHECK(dir.isValid());
	const auto local = dir.filePath(QStringLiteral("values.bin"));
	{
		QFile file(local);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("abc") == 3);
	}
	const auto row = open.open(local, QStringLiteral("/telemetry/values.bin"));
	auto* content = open.contentFor(local);
	CHECK(row >= 0 && content);
	EXPECT("1: a copy opened from disk has no Live", content->live() == nullptr && made == 0);
	EXPECT("1: and says why", content->liveRefusal() ==
	                              QStringLiteral("Live reads the connected device's file; this is a copy"));
	// Read from the connected device, the same tab has Live.
	CHECK(open.reading(local, QStringLiteral("/telemetry/values.bin")) >= 0);
	content->finishReading(true, {});
	EXPECT("1: a file just read from the device has Live", content->liveRefusal().isEmpty() && content->live() != nullptr &&
	                                                        made == 1);
	// A file without a device path says nothing: there is no Live to refuse.
	const auto plain = dir.filePath(QStringLiteral("plain.bin"));
	{
		QFile file(plain);
		CHECK(file.open(QIODevice::WriteOnly) && file.write("abc") == 3);
	}
	open.open(plain);
	EXPECT("1: a plain file has no refusal", open.contentFor(plain)->liveRefusal().isEmpty());
}

void reviewFindings(const QString& folder)
{
	softFailures = 0;
	reviewFindingsLive();
	reviewFindingsNames(folder);
	reviewFindingsOpening(folder);
	reviewFindingsSession(folder);
	CHECK(softFailures == 0);
}

int main(int argc, char** argv)
{
	QCoreApplication app(argc, argv);
	QLocale::setDefault(QLocale::c()); // Figures compared as text.
	for (std::size_t i = 0; i < eventsBytes.size(); ++i)
		eventsBytes[i] = std::byte('a' + i % 26);
	for (std::size_t i = 0; i < largeBytes.size(); ++i)
		largeBytes[i] = std::byte((i * 7) ^ (i >> 9));
	for (std::size_t i = 0; i < settingsBytes.size(); ++i)
		settingsBytes[i] = std::byte('0' + i % 10);
	QTemporaryDir folder;
	CHECK(folder.isValid());
	// The review findings alone, for a quick run: DEVICE_FILES_ONLY_REVIEW=1.
	if (qEnvironmentVariableIsSet("DEVICE_FILES_ONLY_REVIEW")) {
		reviewFindings(folder.path());
		std::printf("Device files UX review findings: %u checks, 0 failures\n", checks);
		return 0;
	}
	CHECK(DeviceFileTransfers::figures(98304, 131072, 43008, 1.2, true) ==
	      QStringLiteral("96 / 128\u00a0KiB · 42\u00a0KiB/s · about 5 s left"));
	CHECK(DeviceFileTransfers::figures(143360, 131072, 0, -1, false).contains(QStringLiteral("growing")));
	// S4-F: every answer of the device's file service in plain words from one
	// table - no numbers, no enumerator names - each with its own term, which
	// the developer view puts after the words.
	{
		namespace words = telemetry::ux::file_status_words;
		const QRegularExpression plain(QStringLiteral("^[a-z][a-z ',-]*[a-z]$"));
		QSet<QString> terms;
		for (unsigned code = 0; code <= static_cast<unsigned>(resource::Status::Busy); ++code) {
			const auto status = static_cast<resource::Status>(code);
			const auto why = words::why(status);
			const auto term = words::term(status);
			if (status == resource::Status::Ok) {
				CHECK(why.isEmpty() && term.isEmpty());
				continue;
			}
			CHECK(plain.match(why).hasMatch() && term.startsWith(QStringLiteral("resource ")) &&
			      term.endsWith(QStringLiteral(" (%1)").arg(code)) && !terms.contains(term));
			terms.insert(term);
		}
		CHECK(words::why(resource::Status(40)) == QStringLiteral("the device reported an error this program does not know (number 40)") &&
		      words::term(resource::Status(40)) == QStringLiteral("resource 40"));
		telemetry::ux::Wording::showTerms(true);
		CHECK(words::said(resource::Status::InvalidFile) == QStringLiteral("the device has no such file [resource InvalidFile (1)]"));
		telemetry::ux::Wording::showTerms(false);
		CHECK(words::said(resource::Status::InvalidFile) == QStringLiteral("the device has no such file"));
	}

	Peer peer{withDescriptor.view()};
	qt::ConnectionSession session;
	DeviceFilesModel files(&session);
	CHECK(!files.available());
	CHECK(session.connectTcpReference(QStringLiteral("127.0.0.1"), peer.listener.serverPort()));
	CHECK(await([&] {
		return files.available() && !files.loading() && files.fileCount() == 4;
	}));
	CHECK(session.ready());
	tree(session, files);
	fileIndexLifetime();
	downloads(session, files, folder.path());
	whatCameMeanwhile(session, files, folder.path());
	transferSafety(session, files, folder.path());
	openInViewer(session, files, folder.path());
	destroyedMidway(session, files, folder.path());
	stalledTransferStaysLive(peer, session, files, folder.path());
	firmwareChange(session, files, folder.path());
	session.disconnect();
	CHECK(await([&] {
		return !files.available();
	}));
	filesOnly(folder.path());
	eventLogAndProblems(folder.path());
	identityFolders(folder.path());
	localPaths(folder.path());
	capitalsOfFiles(folder.path());
	fileContent(folder.path());
	codecs(folder.path());
	textAndTable();
	descriptorCodec(folder.path());
	descriptorFacts();
	valuesCodec(folder.path());
	descriptorWords(folder.path());
	readOnlyFiles(folder.path());
	copyStates(folder.path());
	copyFacts(folder.path());
	valuesFormatting();
	valuesTsvUnits();
	lazyValues();
	lazyDescriptor();
	nestedTrees();
	bigValues();
	jsonCodec(folder.path());
	capabilityCodec(folder.path());
	fileEditing(folder.path());
	fileUndoKinds(folder.path());
	deviceLayer(folder.path());
	deviceRecordSizes(folder.path());
	uploads(folder.path());
	filePieces<512>(folder.path(), 496);
	filePieces<128>(folder.path(), 112);
	filePieces<2048>(folder.path(), 1024);
	fileAppendPublication(folder.path());
	fileViewRetirement(folder.path());
	liveValues(folder.path());
	truncatedList();
	reviewFindings(folder.path());
	std::printf("Device files UX: %u checks, 0 failures\n", checks);
	return 0;
}
