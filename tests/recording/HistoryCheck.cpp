#include <Telemetry/Recording/RecordingHistory.hpp>
#include <Telemetry/Recording/RecordingStore.hpp>
#include <QtCore/QCoreApplication>
#include <QtCore/QCryptographicHash>
#include <QtCore/QDateTime>
#include <QtCore/QDir>
#include <QtCore/QElapsedTimer>
#include <QtCore/QEvent>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QPointer>
#include <QtCore/QProcess>
#include <QtCore/QSysInfo>
#include <QtCore/QTemporaryDir>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtCore/QUuid>
#include <QtSql/QSqlDatabase>
#include <QtSql/QSqlQuery>
#include <QtSql/QSqlError>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <memory>
#include <optional>
#include <set>
using namespace telemetry::recording;
namespace {
int checks = 0, failures = 0, warnings = 0;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; std::fprintf(stderr,"FAIL %d: %s\n",__LINE__,#x); } } while(false)
void messages(QtMsgType type, const QMessageLogContext&, const QString& text)
{
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg) ++warnings;
    std::fprintf(stderr,"Qt: %s\n",qPrintable(text));
}
bool waitFor(const std::function<bool()>& done, int milliseconds = 10000)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed() < milliseconds) { QCoreApplication::processEvents(); QThread::msleep(1); }
    return done();
}
HistoryResult read(RecordingHistory& reader, HistoryRequest request)
{
    std::optional<HistoryResult> result;
    QObject context;
    QObject::connect(&reader, &RecordingHistory::finished, &context, [&](HistoryResult value) {
        CHECK(QThread::currentThread() == QCoreApplication::instance()->thread()); result = std::move(value);
    });
    const auto token = reader.query(request);
    CHECK(token != 0);
    CHECK(waitFor([&] { return result.has_value(); }));
    if (!result) { reader.cancel(); return {}; }
    CHECK(result->token == token && result->generation == request.generation && !reader.busy());
    return std::move(*result);
}
class CancelAtDelivery final : public QObject {
public:
    explicit CancelAtDelivery(RecordingHistory& reader) : reader(reader) { reader.installEventFilter(this); }
    bool invoked = false;
protected:
    bool eventFilter(QObject* receiver,QEvent* event) override {
        if(receiver==&reader && event->type()==QEvent::MetaCall && reader.busy()) {
            invoked=true;reader.cancel();
        }
        return false;
    }
private:
    RecordingHistory& reader;
};
class Db {
public:
    explicit Db(const QString& path) : name(QUuid::createUuid().toString()), db(QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name))
    { db.setDatabaseName(path); CHECK(db.open()); }
    ~Db() { db.close(); db = {}; QSqlDatabase::removeDatabase(name); }
    void exec(const QString& text) { QSqlQuery q(db); CHECK(q.exec(text)); }
private:
    QString name; QSqlDatabase db;
};
RecordedSession session(qint64 key)
{
    RecordedSession result;
    result.key = key; result.nativeSession = QString::number(key); result.admission = QStringLiteral("admission-%1").arg(key);
    result.fingerprint = QByteArray(8,char(key)); result.utcMs = 1000; result.monotonicNs = 0;
    result.fields = {{1,QStringLiteral("dotted\\.group/Sensor\\.Value"), RecordedScalar::F64,false},
        {2,QStringLiteral("dotted\\.group/ExactU64"), RecordedScalar::U64,false},
        {3,QStringLiteral("dotted\\.group/ExactNaN"), RecordedScalar::F32,false},
        {4,QStringLiteral("dotted\\.group/ExactS64"), RecordedScalar::S64,false},
        {5,QStringLiteral("dotted\\.group/EnumU16"), RecordedScalar::U16,true},
        {6,QStringLiteral("dotted\\.group/SignedExact"), RecordedScalar::S64,false}};
    return result;
}
RecordingContext context(const QString& root, QString relative = QStringLiteral("devices/source_1/recordings/history.sqlite"))
{
    RecordingContext result;
    result.folder = QFileInfo(root).canonicalFilePath(); result.file = relative;
    result.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    result.sourceId = QStringLiteral("source_1"); result.sourceConfidence = QStringLiteral("connection-local");
    result.startedUtcMs = 1000; result.monotonicOriginNs = 0; result.initialSession = session(1);
    return result;
}
void bits(RecordedRow& row, double value)
{
    quint64 data; std::memcpy(&data,&value,sizeof(data)); row.field = 1; row.width = 8;
    for (int i=0;i<8;++i) row.raw[i]=quint8(data>>(i*8));
}
RecordedFrame frame(qint64 sequence, double value=0)
{
    RecordedFrame result;
    result.sequence=sequence; result.session=1; result.cycle=sequence; result.count=1;
    result.startedNs=sequence*10-1; result.completedNs=sequence*10; result.utcMs=10000-sequence;
    bits(result.rows[0],value); return result;
}
HistoryRequest request(const RecordingContext& context)
{
    HistoryRequest result;
    result.folder=context.folder; result.file=context.file; result.runId=context.runId;
    result.session=1; result.field=1; result.fromNs=0; result.throughNs=3000; result.generation=77; return result;
}
void fixture(const RecordingContext& parameters)
{
    RecordingStore store;
    CHECK(store.start(parameters,{512,1024*1024}));
    CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
    for(int i=1;i<=200;++i) {
        auto sample=frame(i,i==50?25:i==150?-30:0);
        if(i==2) bits(sample.rows[0],-0.0);
        if(i==75) {sample.status=19;sample.rows[0].field=2;sample.rows[0].width=0;sample.disposition=FrameDisposition::Failed;}
        if(i==101) {sample.rows[0].valueStatus=3;sample.rows[0].width=0;}
        if(i==120) sample.disposition=FrameDisposition::Drained;
        if(i==180) {const auto raw=QByteArray::fromHex("452301000000f87f");std::copy(raw.begin(),raw.end(),sample.rows[0].raw.begin());}
        if(i==100) {
            sample.count=6; sample.rows[1].field=2;sample.rows[1].width=8;sample.rows[1].raw.fill(0xff);
            sample.rows[2].field=3;sample.rows[2].width=4;
            const auto raw=QByteArray::fromHex("4523c17f");std::copy(raw.begin(),raw.end(),sample.rows[2].raw.begin());
            for(const auto& [index,field,encoded]:std::array<std::tuple<int,int,QByteArray>,3>{
                std::tuple{3,4,QByteArray::fromHex("0000000000000080")},
                std::tuple{4,5,QByteArray::fromHex("ffff")},
                std::tuple{5,6,QByteArray::fromHex("010000000000e0ff")}}) {
                sample.rows[index].field=quint32(field);sample.rows[index].width=quint8(encoded.size());
                std::copy(encoded.begin(),encoded.end(),sample.rows[index].raw.begin());
            }
        }
        CHECK(store.submit(sample)==RecordingStore::Submission::Queued);
    }
    CHECK(store.beginSession(session(2)));
    auto next=frame(201,999);next.session=2; CHECK(store.submit(next)==RecordingStore::Submission::Queued);
    CHECK(store.stop()); CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    CHECK(store.progress().committed==201);
}
void ranges(const RecordingContext& parameters)
{
    RecordingHistory reader;
    auto query=request(parameters);query.buckets=1;
    const auto result=read(reader,query);
    CHECK(result.error.isEmpty() && !result.truncated && !result.cancelled);
    CHECK(result.series.path==QStringLiteral("dotted\\.group/Sensor\\.Value"));
    CHECK(result.series.fingerprint==QByteArray(8,char(1)) && result.series.sourceId==QStringLiteral("source_1"));
    CHECK(result.series.runMonotonicOriginNs==parameters.monotonicOriginNs && result.series.hasSamples &&
        result.series.firstSampleNs==10 && result.series.lastSampleNs==2000);
    CHECK(result.scannedRows==200 && result.points.size()<30);
    bool maximum=false,minimum=false,needBreak=true; int gaps=0; HistoryKey previous;
    for(const auto& point:result.points) {
        CHECK(!previous.valid || point.key.monotonicNs>=previous.monotonicNs); previous=point.key;
        if(point.gap!=HistoryPoint::Gap::None) {
            ++gaps;needBreak=true;CHECK(!point.plot && point.breakBefore);
            if(point.key.sequence==101) CHECK(point.itemStatus==0 && point.itemValueStatus==3 && point.valueStatus==0 && point.raw.isEmpty());
            if(point.key.sequence==180) CHECK(point.raw==QByteArray::fromHex("452301000000f87f"));
        } else {
            if(needBreak) CHECK(point.breakBefore);
            needBreak=false; maximum|=point.plot==25; minimum|=point.plot==-30;
        }
    }
    CHECK(maximum && minimum && gaps==4);
    query.mode=HistoryRequest::Mode::RawRange;query.maximumPoints=16;
    std::set<qint64> sequences;int pages=0;
    do {
        const auto page=read(reader,query);CHECK(page.error.isEmpty() && page.points.size()<=16);
        for(const auto& point:page.points) CHECK(sequences.insert(point.key.sequence).second);
        query.after=page.next;++pages;
        CHECK(!page.truncated || page.next.valid);
        if(!page.truncated) break;
    } while(pages<30);
    CHECK(sequences.size()==199 && !sequences.contains(75) && !sequences.contains(201));
    query=request(parameters);query.mode=HistoryRequest::Mode::RawRange;query.maximumScannedRows=10;
    const auto bounded=read(reader,query);
    CHECK(bounded.truncated && bounded.points.size()==10 && bounded.scannedRows==10 && bounded.next.sequence==10);
    query=request(parameters);query.buckets=1;query.maximumPoints=4;
    maximum=minimum=false;pages=0;
    do {
        const auto page=read(reader,query);CHECK(page.error.isEmpty() && page.points.size()<=4);
        for(const auto& point:page.points) {maximum|=point.plot==25;minimum|=point.plot==-30;}
        CHECK(!page.truncated || (!page.points.isEmpty() && page.next.sequence==page.points.back().key.sequence));
        CHECK(!page.truncated || !query.after.valid || page.next.sequence>query.after.sequence);
        query.after=page.next;++pages;if(!page.truncated)break;
    }while(pages<30);
    CHECK(maximum && minimum && pages<30);
    query=request(parameters);query.mode=HistoryRequest::Mode::LatestPlot;query.latestWindowNs=200;
    const auto latest=read(reader,query);CHECK(latest.error.isEmpty() && latest.fromNs==1800 && latest.throughNs==2000);
    CHECK(!latest.points.isEmpty() && latest.points.back().key.sequence==200);
    query.session=2;
    const auto separate=read(reader,query);
    CHECK(separate.error.isEmpty() && separate.series.fingerprint==QByteArray(8,char(2)) && separate.points.size()==1 && separate.points[0].plot==999);
}
void catalogue(const RecordingContext& parameters)
{
    RecordingHistory reader;
    HistoryRequest query;
    query.mode=HistoryRequest::Mode::Catalog;
    query.folder=parameters.folder;query.file=parameters.file;query.generation=88;
    const auto result=read(reader,query);
    CHECK(result.error.isEmpty() && !result.truncated && result.seriesList.size()==12 && result.points.isEmpty());
    bool populated=false,empty=false,second=false;
    std::set<std::pair<qint64,qint64>> identities;
    for(const auto& series:result.seriesList) {
        CHECK(series.runId==parameters.runId && series.runMonotonicOriginNs==parameters.monotonicOriginNs);
        CHECK(identities.emplace(series.session,series.field).second);
        if(series.session==1 && series.field==1) {
            populated=true;CHECK(series.hasSamples && series.firstSampleNs==10 && series.lastSampleNs==2000);
            CHECK(series.path==QStringLiteral("dotted\\.group/Sensor\\.Value") && series.fingerprint==QByteArray(8,char(1)));
        }
        if(series.session==2 && series.field==2) {empty=true;CHECK(!series.hasSamples && series.firstSampleNs==0 && series.lastSampleNs==0);}
        if(series.session==2 && series.field==1) {second=true;CHECK(series.hasSamples && series.firstSampleNs==2010 && series.lastSampleNs==2010 && series.fingerprint==QByteArray(8,char(2)));}
    }
    CHECK(populated && empty && second);
    query.maximumSeries=3;const auto limited=read(reader,query);
    CHECK(limited.error.isEmpty() && limited.truncated && limited.seriesList.size()==3);
    query.maximumSeries=8193;CHECK(reader.query(query)==0 && !reader.problem().isEmpty());
}
void cursor(const RecordingContext& parameters)
{
    RecordingHistory reader;auto query=request(parameters);query.mode=HistoryRequest::Mode::Nearest;query.cursorNs=1505;
    auto nearest=read(reader,query);CHECK(nearest.error.isEmpty() && nearest.points.size()==1 && nearest.points[0].key.sequence==150 && nearest.points[0].plot==-30);
    query.cursorNs=20;nearest=read(reader,query);
    CHECK(nearest.points.size()==1 && nearest.points[0].raw==QByteArray::fromHex("0000000000000080") && nearest.points[0].plot && std::signbit(*nearest.points[0].plot));
    query.field=2;query.cursorNs=1000;nearest=read(reader,query);
    CHECK(nearest.error.isEmpty() && nearest.points.size()==1 && nearest.points[0].raw==QByteArray::fromHex("ffffffffffffffff") && !nearest.points[0].plot);
    query.field=3;nearest=read(reader,query);
    CHECK(nearest.error.isEmpty() && nearest.points.size()==1 && nearest.points[0].raw==QByteArray::fromHex("4523c17f") && !nearest.points[0].plot);
    query.field=4;nearest=read(reader,query);
    CHECK(nearest.error.isEmpty() && nearest.points.size()==1 && nearest.points[0].raw==QByteArray::fromHex("0000000000000080") && !nearest.points[0].plot);
    query.field=5;nearest=read(reader,query);
    CHECK(nearest.error.isEmpty() && nearest.series.enumeration && nearest.points.size()==1 && nearest.points[0].raw==QByteArray::fromHex("ffff") && nearest.points[0].plot==65535);
    query.field=6;nearest=read(reader,query);
    CHECK(nearest.error.isEmpty() && nearest.points.size()==1 && nearest.points[0].raw==QByteArray::fromHex("010000000000e0ff") && nearest.points[0].plot==-9007199254740991.0);
    query.field=1;query.cursorNs=1010;nearest=read(reader,query);
    CHECK(nearest.error.isEmpty() && nearest.points.size()==1 && nearest.points[0].itemValueStatus==3 && nearest.points[0].gap==HistoryPoint::Gap::Status);
    query.mode=HistoryRequest::Mode::AtOrBefore;query.cursorNs=755;
    nearest=read(reader,query);
    CHECK(nearest.error.isEmpty()&&nearest.points.size()==1&&nearest.points[0].key.monotonicNs==750&&nearest.points[0].gap==HistoryPoint::Gap::Event);
}
QByteArray digest(const QString& path)
{
    QFile file(path);CHECK(file.open(QIODevice::ReadOnly));return QCryptographicHash::hash(file.readAll(),QCryptographicHash::Sha256);
}
void refusals(const RecordingContext& parameters)
{
    RecordingHistory reader;auto query=request(parameters);
    QString rawRoot=parameters.folder,rawRelative=parameters.file;rawRoot.detach();rawRelative.detach();
    query.folder=QString::fromRawData(rawRoot.constData(),rawRoot.size());
    query.file=QString::fromRawData(rawRelative.constData(),rawRelative.size());
    std::optional<HistoryResult> frozen;QObject frozenContext;
    QObject::connect(&reader,&RecordingHistory::finished,&frozenContext,[&](HistoryResult value){frozen=std::move(value);});
    CHECK(reader.query(query)!=0);rawRoot.fill(u'X');rawRelative.fill(u'Y');
    CHECK(waitFor([&]{return frozen.has_value();}) && frozen->error.isEmpty() && !frozen->points.isEmpty());
    query=request(parameters);
    query.file=QStringLiteral("devices/missing/recordings/no.sqlite");
    auto result=read(reader,query);CHECK(!result.error.isEmpty());CHECK(!QFileInfo::exists(QDir(parameters.folder).filePath(QStringLiteral("devices/missing"))));
    query=request(parameters);query.file=QStringLiteral("../outside.sqlite");CHECK(!read(reader,query).error.isEmpty());
    query=request(parameters);query.session=999;CHECK(!read(reader,query).error.isEmpty());
    query=request(parameters);query.maximumPoints=4097;CHECK(reader.query(query)==0 && !reader.problem().isEmpty());
    const auto directory=QDir(parameters.folder).filePath(QStringLiteral("devices/source_1/recordings/"));
    const auto original=QDir(parameters.folder).filePath(parameters.file);
    for(const auto& item:std::array<std::pair<QString,QString>,3>{
        std::pair{QStringLiteral("foreign"),QStringLiteral("PRAGMA application_id=7")},
        std::pair{QStringLiteral("wrong-columns"),QStringLiteral("ALTER TABLE samples ADD COLUMN unsupported INTEGER")},
        std::pair{QStringLiteral("unknown-scalar"),QStringLiteral("UPDATE fields SET scalar=257 WHERE id=1")}}) {
        const auto path=directory+item.first+QStringLiteral(".sqlite");CHECK(QFile::copy(original,path));
        {Db db(path);db.exec(item.second);}
        const auto before=digest(path);query=request(parameters);query.file=QStringLiteral("devices/source_1/recordings/%1.sqlite").arg(item.first);
        CHECK(!read(reader,query).error.isEmpty());CHECK(digest(path)==before);
    }
    query=request(parameters);query.mode=HistoryRequest::Mode::RawRange;
    const auto token=reader.query(query);CHECK(token!=0 && reader.query(query)==0);reader.cancel();
    std::optional<HistoryResult> cancelled;QObject context;
    QObject::connect(&reader,&RecordingHistory::finished,&context,[&](HistoryResult value){cancelled=std::move(value);});
    CHECK(waitFor([&]{return cancelled.has_value();}));CHECK(cancelled && cancelled->cancelled && cancelled->points.isEmpty());
    for(const auto mode:{HistoryRequest::Mode::RawRange,HistoryRequest::Mode::Catalog}) {
        RecordingHistory late;CancelAtDelivery atDelivery(late);auto lateRequest=request(parameters);lateRequest.mode=mode;
        const auto result=read(late,lateRequest);
        CHECK(atDelivery.invoked && result.cancelled && result.points.isEmpty() && result.seriesList.isEmpty());
    }
    QPointer<RecordingHistory> owner=new RecordingHistory;
    CHECK(owner->query(request(parameters))!=0);delete owner.data();CHECK(owner.isNull());QCoreApplication::processEvents();
}
void live(const QString& root)
{
    auto parameters=context(root,QStringLiteral("devices/source_1/recordings/live.sqlite"));
    RecordingStore store;CHECK(store.start(parameters));CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
    const auto path=QDir(root).filePath(parameters.file);Db blocker(path);blocker.exec(QStringLiteral("BEGIN IMMEDIATE"));
    CHECK(store.submit(frame(1,12))==RecordingStore::Submission::Queued);
    RecordingHistory reader;auto query=request(parameters);query.mode=HistoryRequest::Mode::RawRange;
    auto hidden=read(reader,query);CHECK(hidden.error.isEmpty() && hidden.points.isEmpty() && store.progress().committed==0);
    blocker.exec(QStringLiteral("COMMIT"));CHECK(waitFor([&]{return store.progress().committed==1;}));
    auto committed=read(reader,query);CHECK(committed.error.isEmpty() && committed.points.size()==1 && committed.points[0].plot==12);
    CHECK(store.stop() && waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
}
// CL-3: the unit and the range a device declared, kept with the value's series.
void declared(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/declared.sqlite"));
    auto& fields=c.initialSession.fields;
    fields[0].unit=QStringLiteral("V");fields[0].low=QByteArray(8,'\0');fields[0].high=QByteArray::fromHex("0000000000c07240");
    fields[2].unit=QString::fromUtf8("\u00b0C");
    fields[3].low=QByteArray(8,'\xff');fields[3].high=QByteArray(8,'\0');
    // Refused whole: one bound, a bound of another width, a unit past 32
    // characters, a unit on an enum.
    for(int wrong=0;wrong<4;++wrong) {
        auto bad=c;auto& field=bad.initialSession.fields[wrong==3?4:0];
        if(wrong==0)field.low.clear();else if(wrong==1)field.high.chop(4);else field.unit=QString(wrong==2?33:1,u'x');
        RecordingStore refused;CHECK(!refused.start(bad));
    }
    const auto write=[](const RecordingContext& run) {
        RecordingStore store;CHECK(store.start(run));CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
        CHECK(store.submit(frame(1,5))==RecordingStore::Submission::Queued);
        CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    };
    write(c);
    RecordingHistory reader;auto q=request(c);q.mode=HistoryRequest::Mode::Catalog;
    const auto find=[](const HistoryResult& catalog,const QString& run,qint64 field) {
        for(const auto& series:catalog.seriesList) if(series.runId==run&&series.field==field) return series;
        return HistorySeries{};
    };
    auto catalog=read(reader,q);CHECK(catalog.error.isEmpty()&&catalog.seriesList.size()==6);
    auto volts=find(catalog,c.runId,1);
    CHECK(volts.unit==u"V"&&volts.low==fields[0].low&&volts.high==fields[0].high);
    CHECK(find(catalog,c.runId,3).unit==QString::fromUtf8("\u00b0C")&&find(catalog,c.runId,3).low.isEmpty());
    CHECK(find(catalog,c.runId,4).unit.isEmpty()&&find(catalog,c.runId,4).high==fields[3].high);
    CHECK(find(catalog,c.runId,2).unit.isEmpty()&&find(catalog,c.runId,2).low.isEmpty());
    // A file from before units were kept: read as it was, without them, and
    // left as it was; a run added to it keeps its own.
    const auto path=QDir(root).filePath(c.file);
    {Db db(path);db.exec("DROP TABLE field_limits");}
    const auto before=digest(path);
    catalog=read(reader,q);volts=find(catalog,c.runId,1);
    CHECK(catalog.error.isEmpty()&&catalog.seriesList.size()==6&&volts.field==1&&volts.unit.isEmpty()&&volts.low.isEmpty());
    CHECK(digest(path)==before);
    auto next=c;next.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);next.startedUtcMs+=1000;write(next);
    catalog=read(reader,q);
    CHECK(catalog.error.isEmpty()&&catalog.seriesList.size()==12&&find(catalog,next.runId,1).unit==u"V"&&find(catalog,c.runId,1).unit.isEmpty());
    // A bound of the wrong width is no range: the catalogue says so.
    {Db db(path);db.exec("UPDATE field_limits SET high=x'00' WHERE field=1");}
    catalog=read(reader,q);CHECK(!catalog.error.isEmpty());
}
void categorical(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/categorical.sqlite"));
    c.initialSession.fields={{1,QStringLiteral("control/State"),RecordedScalar::U16,true}};
    auto& field=c.initialSession.fields.front();
    field.labels={{QByteArray::fromHex("0000"),"Idle"},{QByteArray::fromHex("0100"),"Run"},{QByteArray::fromHex("0200"),"Fault"}};
    field.labelsComplete=true;
    RecordingStore store;CHECK(store.start(c));CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
    for(int i=1;i<=5;++i) {
        auto f=frame(i);f.completedNs=(i==3?2:i)*10;f.startedNs=f.completedNs-1;
        f.rows[0].width=2;f.rows[0].raw.fill(0);f.rows[0].raw[0]=quint8(i<=3?i-1:5-i);
        CHECK(store.submit(f)==RecordingStore::Submission::Queued);
    }
    CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    RecordingHistory reader;auto q=request(c);q.buckets=1;
    auto values=read(reader,q);
    CHECK(values.error.isEmpty()&&!values.truncated&&values.points.size()==5);
    CHECK(values.series.labelsComplete&&values.series.labels.size()==3&&values.series.labels[1].name=="Run");
    if(values.points.size()==5) CHECK(values.points[1].raw==QByteArray::fromHex("0100")&&values.points[3].raw==QByteArray::fromHex("0100"));
    q.maximumPoints=4;values=read(reader,q);CHECK(values.truncated&&values.points.size()==4&&values.next.valid);
    q.fromNs=15;q.throughNs=45;values=read(reader,q);
    CHECK(values.truncated&&values.points.size()==4&&values.scannedRows==4&&values.next.sequence==4);
    if(values.points.size()==4) CHECK(values.points.front().boundary&&!values.points.back().boundary);
    q.after=values.next;values=read(reader,q);
    CHECK(!values.truncated&&!values.next.valid&&values.points.size()==1&&values.points[0].boundary&&values.points[0].key.sequence==5);
    q.after={};
    q.mode=HistoryRequest::Mode::AtOrBefore;q.cursorNs=19;
    values=read(reader,q);CHECK(values.points.size()==1&&values.points[0].plot==0);
    q.cursorNs=20;values=read(reader,q);CHECK(values.points.size()==1&&values.points[0].plot==2&&values.points[0].key.sequence==3);
    q.cursorNs=0;values=read(reader,q);CHECK(values.points.isEmpty());
    // A recording of an older format (version 1 to 6) is
    // not read: it says so in words and stays as it was; nothing is converted,
    // and a new run is not added to it.
    const auto path=QDir(root).filePath(c.file);
    const auto legacy=QDir(root).filePath(QStringLiteral("devices/source_1/recordings/categorical-v5.sqlite"));
    CHECK(QFile::copy(path,legacy));
    {Db db(legacy);db.exec("PRAGMA user_version=5");}
    q.file=QStringLiteral("devices/source_1/recordings/categorical-v5.sqlite");q.cursorNs=25;
    const auto before=digest(legacy);values=read(reader,q);
    CHECK(values.oldPaths&&values.error==recordingOldPathsWords()&&values.points.isEmpty()&&digest(legacy)==before);
    auto next=c;next.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);next.file=q.file;
    RecordingStore append;CHECK(append.start(next));
    CHECK(waitFor([&]{return append.progress().state==RecordingStore::State::Failed;})&&
          append.progress().error.contains(QStringLiteral("older format"))&&digest(legacy)==before);

    for (const bool badComplete : {true, false}) {
        const auto relative=badComplete ? QStringLiteral("devices/source_1/recordings/bad-complete.sqlite")
                                       : QStringLiteral("devices/source_1/recordings/bad-ordinal.sqlite");
        CHECK(QFile::copy(path,QDir(root).filePath(relative)));
        {
            Db corrupt(QDir(root).filePath(relative));
            corrupt.exec("PRAGMA ignore_check_constraints=ON");
            if (badComplete) corrupt.exec("UPDATE enum_metadata SET complete=4294967297");
            else {
                corrupt.exec("DELETE FROM enum_labels WHERE ordinal<>0");
                corrupt.exec("UPDATE enum_labels SET ordinal=4294967296");
            }
        }
        auto malformed=request(c);malformed.file=relative;
        CHECK(!read(reader,malformed).error.isEmpty());
    }
    // An out-of-budget right anchor must not be decoded early. Report the
    // complete bounded prefix, then validate that actual row on continuation.
    const auto deferred=QStringLiteral("devices/source_1/recordings/deferred-successor.sqlite");
    CHECK(QFile::copy(path,QDir(root).filePath(deferred)));
    {Db corrupt(QDir(root).filePath(deferred));corrupt.exec("UPDATE samples SET raw=x'00' WHERE sequence=5");}
    auto bounded=request(c);bounded.file=deferred;bounded.fromNs=15;bounded.throughNs=45;bounded.maximumPoints=4;
    values=read(reader,bounded);
    CHECK(values.error.isEmpty()&&values.truncated&&values.points.size()==4&&values.next.sequence==4);
    bounded.after=values.next;CHECK(!read(reader,bounded).error.isEmpty());
    // A resumed page does not decode the already-consumed leading anchor.
    const auto resumed=QStringLiteral("devices/source_1/recordings/consumed-predecessor.sqlite");
    CHECK(QFile::copy(path,QDir(root).filePath(resumed)));
    bounded.file=resumed;bounded.after={};bounded.maximumScannedRows=1;
    values=read(reader,bounded);CHECK(values.truncated&&values.points.size()==1&&values.next.sequence==1);
    bounded.after=values.next;
    {Db corrupt(QDir(root).filePath(resumed));corrupt.exec("UPDATE samples SET raw=x'00' WHERE sequence=1");}
    values=read(reader,bounded);
    CHECK(values.error.isEmpty()&&values.truncated&&values.points.size()==1&&values.scannedRows==1&&values.next.sequence==2);
}
void categoricalBoundaries(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/boundaries.sqlite"));
    c.initialSession.fields={{1,QStringLiteral("control/Enabled"),RecordedScalar::Boolean,false},
                             {2,QStringLiteral("control/Mode"),RecordedScalar::U16,true}};
    RecordingStore store;CHECK(store.start(c));
    CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
    for (int i=1;i<=4;++i) {
        auto f=frame(i);f.completedNs=i==4?90:i==3?50:i==2?30:10;f.startedNs=f.completedNs-1;
        f.count=2;
        f.rows[0].field=1;f.rows[0].width=1;f.rows[0].raw.fill(0);f.rows[0].raw[0]=i==2?1:0;
        f.rows[1].field=2;f.rows[1].width=2;f.rows[1].raw.fill(0);f.rows[1].raw[0]=quint8(i-1);
        if (i==3) {f.status=19;f.disposition=FrameDisposition::Failed;f.count=1;f.rows[0].field=2;f.rows[0].width=0;}
        CHECK(store.submit(f)==RecordingStore::Submission::Queued);
    }
    auto second=c.initialSession;second.key=2;second.nativeSession="2";second.admission="second";
    CHECK(store.beginSession(second));
    auto next=frame(5);next.session=2;next.completedNs=110;next.startedNs=109;next.count=1;
    next.rows[0].field=1;next.rows[0].width=1;next.rows[0].raw.fill(0);next.rows[0].raw[0]=1;
    CHECK(store.submit(next)==RecordingStore::Submission::Queued);
    CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    RecordingHistory reader;
    for (const quint32 field : {quint32(1),quint32(2)}) {
        auto q=request(c);q.field=field;q.fromNs=15;q.throughNs=25;
        auto result=read(reader,q);
        CHECK(result.error.isEmpty()&&!result.truncated&&result.scannedRows==2&&result.points.size()==2);
        if(result.points.size()==2) {
            CHECK(result.points[0].key.monotonicNs==10&&result.points[1].key.monotonicNs==30);
            CHECK(result.points[0].boundary&&result.points[1].boundary);
            CHECK(result.points[0].breakBefore&&!result.points[1].breakBefore);
        }
        q.mode=HistoryRequest::Mode::RawRange;result=read(reader,q);
        CHECK(result.error.isEmpty()&&result.points.isEmpty());
        q.mode=HistoryRequest::Mode::AtOrBefore;q.cursorNs=25;result=read(reader,q);
        CHECK(result.points.size()==1&&result.points[0].key.monotonicNs==10&&!result.points[0].boundary);
        q.mode=HistoryRequest::Mode::PlotRange;q.fromNs=35;q.throughNs=45;result=read(reader,q);
        CHECK(result.points.size()==2&&result.points[0].plot.has_value()&&!result.points[1].plot);
        if(result.points.size()==2) CHECK(result.points[1].boundary&&result.points[1].key.monotonicNs==50&&result.points[1].breakBefore);
        q.fromNs=55;q.throughNs=85;result=read(reader,q);
        CHECK(result.points.size()==2&&!result.points[0].plot&&result.points[1].plot.has_value());
        if(result.points.size()==2) CHECK(result.points[0].key.monotonicNs==50&&result.points[1].key.monotonicNs==90&&result.points[1].breakBefore);
        q.fromNs=91;q.throughNs=109;result=read(reader,q);
        CHECK(result.points.size()==1&&result.points[0].boundary&&result.points[0].key.monotonicNs==90);
        q.fromNs=0;q.throughNs=9;result=read(reader,q);
        CHECK(result.points.size()==1&&result.points[0].boundary&&result.points[0].key.monotonicNs==10&&result.points[0].breakBefore);
        q.mode=HistoryRequest::Mode::LatestPlot;q.latestWindowNs=5;result=read(reader,q);
        CHECK(result.fromNs==85&&result.throughNs==90&&result.points.size()==2);
        if(result.points.size()==2) CHECK(result.points[0].boundary&&!result.points[1].boundary&&result.points[0].key.monotonicNs==50);
        q.mode=HistoryRequest::Mode::PlotRange;q.fromNs=15;q.throughNs=85;q.maximumPoints=4;
        result=read(reader,q);
        CHECK(result.points.size()==4&&!result.truncated&&result.scannedRows==4);
        if(result.points.size()==4) CHECK(result.points.front().boundary&&result.points.back().boundary);
        q.maximumScannedRows=1;
        QVector<qint64> sequences;int pages=0;
        do {
            result=read(reader,q);++pages;
            CHECK(result.error.isEmpty()&&result.points.size()<=1&&result.scannedRows<=1);
            for(const auto& point:result.points) sequences.push_back(point.key.sequence);
            if(result.truncated) CHECK(result.next.valid&&(!q.after.valid||result.next.sequence>q.after.sequence));
            q.after=result.next;
        } while(result.truncated&&pages<6);
        CHECK((sequences==QVector<qint64>{1,2,3,4})&&pages==4&&!result.truncated);
    }
}
} // namespace
// Values inside a struct Field are series of their own: listed by their
// path after their Field's, read by their 64-bit key.
void memberCatalogue(const QString& root)
{
    auto parameters = context(root, QStringLiteral("devices/source_1/recordings/members.sqlite"));
    const quint64 gainKey = 9 | quint64{1} << 32, sampleKey = 9 | quint64{6} << 32;
    RecordedField gain{gainKey, QStringLiteral("device/Config.Gain"), RecordedScalar::F64, false};
    gain.endpoint = 9;
    RecordedField sample = gain; sample.id = sampleKey; sample.path = QStringLiteral("device/Config.Samples[3]");
    parameters.initialSession.fields = {sample, gain, {7, QStringLiteral("device/Config2"), RecordedScalar::F64, false}};
    RecordingStore store;
    CHECK(store.start(parameters));
    CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
    for (int i = 1; i <= 3; ++i) {
        auto read = frame(i, i * 1.5);
        // The last as a Field of a Batch (WL-6), read back as it was recorded.
        read.operation = i == 3 ? RecordedOperation::Batch : RecordedOperation::FieldRead;
        read.count = 2;
        read.rows[0].field = gainKey;
        read.rows[1] = read.rows[0];
        read.rows[1].field = sampleKey;
        CHECK(store.submit(read) == RecordingStore::Submission::Queued);
    }
    CHECK(store.stop()); CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    RecordingHistory reader;
    HistoryRequest query;
    query.mode = HistoryRequest::Mode::Catalog;
    query.folder = parameters.folder; query.file = parameters.file;
    auto result = read(reader, query);
    CHECK(result.error.isEmpty() && result.seriesList.size() == 3);
    // By path: device/Config.Gain, device/Config.Samples[3], then device/Config2.
    CHECK(result.seriesList[0].path == QStringLiteral("device/Config.Gain") && result.seriesList[0].field == qint64(gainKey) &&
          result.seriesList[0].endpoint == 9);
    CHECK(result.seriesList[1].path == QStringLiteral("device/Config.Samples[3]") &&
          result.seriesList[2].path == QStringLiteral("device/Config2") &&
          result.seriesList[2].field == 7 && result.seriesList[2].endpoint == 7);
    query = request(parameters);
    query.mode = HistoryRequest::Mode::RawRange;
    query.field = qint64(sampleKey);
    result = read(reader, query);
    CHECK(result.error.isEmpty() && result.series.path == QStringLiteral("device/Config.Samples[3]") && result.points.size() == 3);
    CHECK(result.points[2].plot && *result.points[2].plot == 4.5);
    CHECK(result.points[0].operation == RecordedOperation::FieldRead &&
          result.points[2].operation == RecordedOperation::Batch);
}

// Every older version (1 to 6) is refused in words, its catalogue too; a
// value's key that names another endpoint is refused in version 7.
void legacyFile(const QString& root)
{
    const auto relative = QStringLiteral("devices/source_1/recordings/legacy.sqlite");
    auto parameters = context(root, relative);
    RecordingStore store;
    CHECK(store.start(parameters));
    CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
    for (int i = 1; i <= 4; ++i) CHECK(store.submit(frame(i, i)) == RecordingStore::Submission::Queued);
    CHECK(store.stop()); CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    const auto path = QDir(parameters.folder).filePath(relative);
    RecordingHistory reader;
    for (const int version : {1, 2, 3, 4, 5, 6}) {
        const auto name = QStringLiteral("devices/source_1/recordings/legacy-v%1.sqlite").arg(version);
        const auto copy = QDir(parameters.folder).filePath(name);
        CHECK(QFile::copy(path, copy));
        {Db db(copy);db.exec(QStringLiteral("PRAGMA user_version=%1").arg(version));}
        HistoryRequest old;
        old.mode = HistoryRequest::Mode::Catalog;
        old.folder = parameters.folder; old.file = name;
        const auto refused = read(reader, old);
        CHECK(refused.oldPaths && refused.error == recordingOldPathsWords() && refused.seriesList.isEmpty());
    }
    // A version this reader does not know is refused too, and not as old.
    {
        const auto name = QStringLiteral("devices/source_1/recordings/legacy-v8.sqlite");
        CHECK(QFile::copy(path, QDir(parameters.folder).filePath(name)));
        {Db db(QDir(parameters.folder).filePath(name));db.exec("PRAGMA user_version=8");}
        HistoryRequest newer;
        newer.mode = HistoryRequest::Mode::Catalog;
        newer.folder = parameters.folder; newer.file = name;
        const auto refused = read(reader, newer);
        CHECK(!refused.oldPaths && !refused.error.isEmpty());
    }
    {
        // A key above 2^32 must carry its endpoint in its low word.
        const auto copy = QDir(parameters.folder).filePath(QStringLiteral("devices/source_1/recordings/legacy-bad.sqlite"));
        CHECK(QFile::copy(path, copy));
        {Db db(copy);db.exec(QStringLiteral("UPDATE fields SET id=%1 WHERE id=2").arg(qint64(3 | quint64{1} << 32)));}
        HistoryRequest bad;
        bad.mode = HistoryRequest::Mode::Catalog;
        bad.folder = parameters.folder; bad.file = QStringLiteral("devices/source_1/recordings/legacy-bad.sqlite");
        const auto refused = read(reader, bad);
        CHECK(!refused.error.isEmpty() && !refused.oldPaths);
    }
    auto query = request(parameters);
    query.mode = HistoryRequest::Mode::RawRange;
    const auto result = read(reader, query);
    CHECK(result.error.isEmpty() && result.points.size() == 4 && result.series.endpoint == 1);
}

// Everything a Watchlist holds, 8,192 values, each under a path of 200 characters: one session
// takes them, and the reader's catalogue names every one of them with its readings.
void fullList(const QString& root)
{
    constexpr int values=8192;
    auto c=context(root,QStringLiteral("devices/source_1/recordings/full-list.sqlite"));
    auto& fields=c.initialSession.fields;fields.clear();
    const auto path=[](int i) {
        return QStringLiteral("station/%1/%2/Value%3").arg(QString(90,u'a'),QString(90,u'b')).arg(i,6,10,u'0');
    };
    CHECK(path(0).size()>=200);
    for(int i=0;i<values;++i)fields.push_back({quint64(i)+1,path(i),RecordedScalar::F32,false});
    RecordingStore store;const bool started=store.start(c);CHECK(started);
    std::printf("full list: %d values, paths of %d characters: %s\n",values,int(path(0).size()),
        started?"taken":qPrintable(store.progress().error));
    if(!started)return;
    CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;},60000));
    const auto width=int(std::tuple_size_v<decltype(RecordedFrame::rows)>);
    for(int first=0;first<values;first+=width) {
        RecordedFrame f;f.sequence=first/width+1;f.session=1;f.startedNs=f.sequence*10;f.completedNs=f.startedNs+5;
        f.count=quint8(width);
        for(int i=0;i<width;++i) {
            auto& row=f.rows[size_t(i)];row.field=quint64(first+i)+1;row.width=4;
            const float value=float(first+i);std::memcpy(row.raw.data(),&value,4);
        }
        CHECK(store.submit(f)==RecordingStore::Submission::Queued);
    }
    CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;},60000));
    CHECK(store.progress().committed==values/width);
    RecordingHistory reader;auto q=request(c);q.mode=HistoryRequest::Mode::Catalog;q.maximumSeries=values;
    const auto catalog=read(reader,q);
    CHECK(catalog.error.isEmpty()&&!catalog.truncated&&catalog.seriesList.size()==values);
    std::set<qint64> named;
    for(const auto& series:catalog.seriesList)
        if(series.hasSamples&&series.path==path(int(series.field)-1))named.insert(series.field);
    CHECK(int(named.size())==values);
    q=request(c);q.mode=HistoryRequest::Mode::LatestPlot;q.field=values;q.latestWindowNs=1000000;
    const auto last=read(reader,q);
    CHECK(last.error.isEmpty()&&last.points.size()==1&&last.points[0].plot==values-1);
    q.mode=HistoryRequest::Mode::Catalog;q.maximumSeries=values+1;CHECK(reader.query(q)==0&&!reader.problem().isEmpty());
}
// A file lists all of its runs, however many values each has. The catalogue brings the values of
// the newest that fit, says which are whole, and another session's are read by themselves; a
// path is found in every run.
void runsApart(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/runs-apart.sqlite"));
    const auto list=[](int first,int values) {
        QVector<RecordedField> fields;
        for(int i=first;i<first+values;++i)fields.push_back({quint64(i)+1,QStringLiteral("load/V%1").arg(i,3,10,u'0'),RecordedScalar::F32,false});
        return fields;
    };
    const auto one=[](qint64 sequence,qint64 session,quint64 field) {
        RecordedFrame f;f.sequence=sequence;f.session=session;f.startedNs=1000*sequence;f.completedNs=f.startedNs+5;f.count=1;
        f.rows[0].field=field;f.rows[0].width=4;return f;
    };
    // The oldest run has two sessions, 60 values and then 50 of them; the next 100 of its own; the
    // newest 60, not read once.
    const std::array<QString,3> ids{QUuid::createUuid().toString(QUuid::WithoutBraces),QUuid::createUuid().toString(QUuid::WithoutBraces),
        QUuid::createUuid().toString(QUuid::WithoutBraces)};
    for(int run=0;run<3;++run) {
        c.runId=ids[size_t(run)];c.startedUtcMs=1000*(run+1);c.initialSession.fields=run==1?list(30,100):list(0,60);
        RecordingStore store;CHECK(store.start(c)&&waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
        if(run<2)CHECK(store.submit(one(1,1,40))==RecordingStore::Submission::Queued);
        if(run==0) {
            auto next=c.initialSession;next.key=2;next.fields=list(0,50);
            CHECK(store.beginSession(next)&&store.submit(one(2,2,40))==RecordingStore::Submission::Queued&&
                store.submit(one(3,2,40))==RecordingStore::Submission::Queued);
        }
        CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    }
    RecordingHistory reader;
    const auto ask=[&](HistoryRequest::Mode mode,int most) {
        auto q=request(c);q.mode=mode;q.maximumSeries=most;return q;
    };
    auto all=read(reader,ask(HistoryRequest::Mode::Catalog,recordingValues));
    CHECK(all.error.isEmpty()&&!all.truncated&&!all.sessionsTruncated&&all.seriesList.size()==60+100+50+60&&all.runs.size()==4&&all.sessionsListed==4);
    const auto is=[&](int at,int run,qint64 session){return all.runs[at].runId==ids[size_t(run)]&&all.runs[at].session==session;};
    CHECK(is(0,2,1)&&is(1,1,1)&&is(2,0,2)&&is(3,0,1));
    CHECK(!all.runs[0].hasSamples&&all.runs[2].hasSamples&&all.runs[2].firstSampleNs==2005&&all.runs[2].lastSampleNs==3005&&
        all.runs[1].utcMs==2000&&all.runs[1].state==u"closed");
    // The runs are in the order of their values.
    CHECK(all.seriesList.front().runId==ids[2]&&all.seriesList.back().runId==ids[0]&&all.seriesList.back().session==1);
    // Fewer values than there are: every run all the same, and how many of them have all of theirs.
    for(const auto& [most,listed]:{std::pair{170,2},std::pair{160,2},std::pair{159,1},std::pair{60,1},std::pair{10,0}}) {
        const auto some=read(reader,ask(HistoryRequest::Mode::Catalog,most));
        CHECK(some.error.isEmpty()&&some.truncated&&some.seriesList.size()==most&&some.runs==all.runs&&some.sessionsListed==listed);
    }
    // One session's, whichever it is.
    auto values=ask(HistoryRequest::Mode::Values,recordingValues);values.runId=ids[0];values.session=2;
    auto session=read(reader,values);
    CHECK(session.error.isEmpty()&&!session.truncated&&session.runs.isEmpty()&&session.seriesList.size()==50&&
        std::all_of(session.seriesList.begin(),session.seriesList.end(),[&](const auto& s){return s.runId==ids[0]&&s.session==2;}));
    values.maximumSeries=49;session=read(reader,values);CHECK(session.truncated&&session.seriesList.size()==49);
    values.session=3;CHECK(!read(reader,values).error.isEmpty());
    // Every value the run ever had, once: 50 as the second session has them, and the ten it had no more.
    values.session=0;values.maximumSeries=recordingValues;session=read(reader,values);
    CHECK(session.error.isEmpty()&&!session.truncated&&session.runs.isEmpty()&&session.seriesList.size()==60);
    for(int i=0;i<session.seriesList.size();++i) {
        const auto& s=session.seriesList[i];
        CHECK(s.path==QStringLiteral("load/V%1").arg(i,3,10,u'0')&&s.runId==ids[0]&&s.session==(i<50?2:1)&&s.field==i+1&&s.hasSamples==(i==39));
    }
    values.maximumSeries=59;session=read(reader,values);CHECK(session.truncated&&session.seriesList.size()==59);
    values.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);CHECK(!read(reader,values).error.isEmpty());
    // A path in every run that has it, the newest first.
    auto paths=ask(HistoryRequest::Mode::Catalog,recordingValues);paths.paths={QStringLiteral("load/V039"),QStringLiteral("load/V055"),QStringLiteral("load/None")};
    const auto parts=read(reader,paths);
    CHECK(parts.error.isEmpty()&&!parts.truncated&&parts.runs.isEmpty()&&parts.seriesList.size()==4+3&&parts.seriesList.front().runId==ids[2]&&
        std::count_if(parts.seriesList.begin(),parts.seriesList.end(),[](const auto& s){return s.path==u"load/V039"&&s.hasSamples;})==3);
    // The bounds: of the sessions listed, and of what is asked.
    auto few=ask(HistoryRequest::Mode::Catalog,recordingValues);few.maximumSessions=2;
    const auto two=read(reader,few);
    CHECK(two.sessionsTruncated&&two.truncated&&two.runs.size()==2&&two.sessionsListed==2&&two.seriesList.size()==160);
    few.maximumSessions=recordingSessions+1;CHECK(reader.query(few)==0&&!reader.problem().isEmpty());
    few.maximumSessions=0;CHECK(reader.query(few)==0);
    // The caller's own text: what becomes of it after the query is asked does not matter. The first
    // query keeps the reader busy meanwhile.
    HistoryReader direct;
    QObject consumer;
    std::array<HistoryResult,2> got;
    int done=0;
    auto text=QString::fromLatin1("load/V039");
    auto borrowed=paths;borrowed.paths={QString::fromRawData(text.constData(),text.size())};
    CHECK(direct.submit(&consumer,ask(HistoryRequest::Mode::Catalog,recordingValues),[&](HistoryResult r){got[0]=std::move(r);++done;},0)!=0&&
        direct.submit(&consumer,borrowed,[&](HistoryResult r){got[1]=std::move(r);++done;},1)!=0);
    text.fill(QChar(u'x')); // in place: no other string owns it
    CHECK(waitFor([&]{return done==2;})&&got[0].runs.size()==4&&got[1].error.isEmpty()&&got[1].seriesList.size()==4);
    // Cancelled when the reader had already answered: nothing of the answer comes.
    HistoryResult late;
    const auto answered=direct.statistics().queries;
    CHECK(direct.submit(&consumer,ask(HistoryRequest::Mode::Catalog,recordingValues),[&](HistoryResult r){late=std::move(r);++done;})!=0);
    for(int i=0;i<5000&&direct.statistics().queries==answered;++i)QThread::msleep(1);
    direct.cancel(&consumer);
    CHECK(waitFor([&]{return done==3;})&&late.cancelled&&late.seriesList.isEmpty()&&late.runs.isEmpty()&&late.sessionsListed==0);
    paths.paths=QStringList(65,QStringLiteral("load/V039"));CHECK(reader.query(paths)==0);
    paths.paths={QString()};CHECK(reader.query(paths)==0);
}
// Others are recorded from now on, and it goes on: such a session is no break of its run. It is one where
// nothing was read for longer than about two readings, and where the connection was another one.
void otherValues(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/other-values.sqlite"));
    constexpr double second=1e9;
    struct Part{qint64 from;const char* reason;const char* native;std::vector<double> cycles;qint64 goesOnFrom;bool pushed=false;};
    // The seconds each cycle ended at, of two requests each; a device that pushes has one cycle for all.
    const std::array<Part,13> parts{{{1,"admission","1",{10,20,30},0},
        {2,"watchlist","1",{42},1},                  // a reading every ten seconds, and this one after twelve
        {3,"values","1",{52,62},2},                  // the session before had one: this one says how often
        {4,"watchlist","1",{102,112},0},             // forty seconds of nothing
        {5,"connection","2",{113,123},0},            // at once, but the connection was lost
        {6,"values","3",{124,134},0},                // others were chosen while it was
        {7,"watchlist","3",{},0},                    // changed again before a reading came
        {8,"watchlist","3",{146},6},
        {9,"connection","4",{},0},{10,"values","4",{150,150.1},0},
        {11,"watchlist","4",{150.9},0},              // not a second, and eight readings
        {12,"values","4",{152.1,155.1,158.1},11,true},{13,"watchlist","4",{164.1,167.1},12,true}}};
    c.initialSession.nativeSession=QStringLiteral("1");
    RecordingStore store;
    CHECK(store.start(c)&&waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
    qint64 sequence=0,cycle=0;
    for(const auto& part:parts) {
        auto next=session(part.from);next.reason=QLatin1String(part.reason);next.nativeSession=QLatin1String(part.native);
        if(part.from>1)CHECK(store.beginSession(next));
        for(const auto at:part.cycles) {
            cycle+=!part.pushed;
            for(int portion=0;portion<(part.pushed?1:2);++portion) {
                auto one=frame(++sequence,1);one.session=part.from;one.cycle=cycle;one.portion=portion;
                one.completedNs=qint64((at-0.05*(part.pushed?0:1-portion))*second);one.startedNs=one.completedNs-1000;
                CHECK(store.submit(one)==RecordingStore::Submission::Queued);
            }
        }
    }
    CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    // The next run of the file begins with a list that was changed: it goes on from nothing.
    c.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);c.startedUtcMs+=170000;c.monotonicOriginNs=c.initialSession.monotonicNs=qint64(170*second);
    c.initialSession.reason=QStringLiteral("watchlist");
    RecordingStore later;
    CHECK(later.start(c)&&waitFor([&]{return later.progress().state==RecordingStore::State::Recording;}));
    auto one=frame(1,1);one.completedNs=qint64(170.5*second);one.startedNs=one.completedNs-1;CHECK(later.submit(one)==RecordingStore::Submission::Queued);
    CHECK(later.stop()&&waitFor([&]{return later.progress().state==RecordingStore::State::Finished;}));
    RecordingHistory reader;
    auto q=request(c);q.mode=HistoryRequest::Mode::Catalog;
    const auto all=read(reader,q);
    CHECK(all.error.isEmpty()&&all.runs.size()==qsizetype(parts.size())+1&&all.runs.front().goesOnFrom==0);
    for(const auto& run:all.runs)
        if(run.runId!=c.runId) {
            const auto& part=parts[size_t(run.session-1)];
            if(run.goesOnFrom!=part.goesOnFrom)std::printf("session %lld goes on from %lld, not from %lld\n",run.session,run.goesOnFrom,part.goesOnFrom);
            CHECK(run.goesOnFrom==part.goesOnFrom);
        }
}
// Whether a changed list is a break of the run goes by how often it was read there: not by one silence, nor by a pace of
// long ago, nor by how fast the requests of one cycle follow one another. A hiccup of the computer is none, and what is
// longer than that is one, however fast the readings come.
void usualPace(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/usual-pace.sqlite"));
    const auto every=[](double step,int times,double from=0){std::vector<double> out;for(int i=1;i<=times;++i)out.push_back(from+i*step);return out;};
    const auto then=[](std::vector<double> first,const std::vector<double>& more){const auto end=first.empty()?0:first.back();for(const auto at:more)first.push_back(end+at);return first;};
    // Before the change; how long nothing came; what came after it; whether the run goes on. portions: requests of a cycle,
    // 5 ms apart; 0 for a device that pushes, whose readings are all of one cycle.
    struct Case{const char* what;std::vector<double> before;double hole;std::vector<double> after;bool goesOn;int portions=1;};
    const auto silentOnce=then(then(every(0.1,20),{60}),every(0.1,250));
    const auto farApart=then(every(1,20),{600});
    const auto slowed=then(every(0.1,300),every(10,6)),quickened=then(every(10,20),every(0.1,30));
    const auto twiceSilent=then(then(then(every(0.1,20),{30}),every(0.1,3)),then({40},every(0.1,3)));
    const std::vector<Case> cases{
        {"pushed, silent for a minute once, 140 s",silentOnce,140,every(0.1,20),false,0},
        {"the same, 5 s",silentOnce,5,every(0.1,20),false,0},
        {"the same, 0.2 s",silentOnce,0.2,every(0.1,20),true,0},
        {"polled, ten minutes between the last two, twenty at the change",farApart,1200,every(1,20),false},
        {"the same, 2 s",farApart,2,every(1,20),true},
        {"every 0.1 s, then every 10 s, 12 s",slowed,12,every(10,3),true},
        {"the same, 40 s",slowed,40,every(10,3),false},
        {"every 10 s, then every 0.1 s, 5 s",quickened,5,every(0.1,20),false},
        {"every 0.1 s, twice silent among the last, 0.25 s",twiceSilent,0.25,every(0.1,20),true},
        {"the same, 3 s",twiceSilent,3,every(0.1,20),false},
        {"every 10 ms, 0.95 s",every(0.01,100),0.95,every(0.01,100),false},
        {"every 10 ms, 0.3 s",every(0.01,100),0.3,every(0.01,100),false},
        {"every 10 ms, a hiccup of 0.2 s",every(0.01,100),0.2,every(0.01,100),true},
        {"every 10 ms, at once",every(0.01,100),0.01,every(0.01,100),true},
        {"every minute, one missed",every(60,10),120,every(60,10),true},
        {"every minute, three missed",every(60,10),240,every(60,10),false},
        {"a list of 3200 values every 2 s, 2.5 s",every(2,12),2.5,every(2,12),true,100},
        {"the same, 6 s",every(2,12),6,every(2,12),false,100},
        {"one cycle of many requests, and every 10 s after it, 9 s",every(1,1),9,every(10,3),true,40},
        {"one reading before and one after, 5 s",every(1,1),5,every(1,1),false},
        {"the second one said how often",every(1,1),5,every(5,2),true}};
    QHash<QString,qsizetype> of;
    for(qsizetype i=0;i<qsizetype(cases.size());++i) {
        const auto& one=cases[size_t(i)];
        c.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);c.startedUtcMs=1000+i*100'000'000;of.insert(c.runId,i);
        RecordingStore store;
        CHECK(store.start(c)&&waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
        qint64 sequence=0,cycle=0;
        const auto reads=[&](const std::vector<double>& ends,qint64 session,double from) {
            for(const auto at:ends) {
                cycle+=one.portions>0||cycle==0;
                for(int portion=0,all=std::max(1,one.portions);portion<all;++portion) {
                    auto f=frame(++sequence,1);f.session=session;f.cycle=cycle;f.portion=portion;
                    f.completedNs=qint64((from+at-0.005*(all-1-portion))*1e9);f.startedNs=f.completedNs-1000;
                    if(!waitFor([&]{return store.hasCapacity();})||store.submit(f)!=RecordingStore::Submission::Queued)return false;
                }
            }
            return true;
        };
        auto next=session(2);next.nativeSession=c.initialSession.nativeSession;next.reason=QStringLiteral("watchlist");
        // The hole is from the last request before it to the first one after it.
        const double first=one.before.back()+one.hole+0.005*(std::max(1,one.portions)-1)-one.after.front();
        CHECK(reads(one.before,1,0)&&store.beginSession(next)&&reads(one.after,2,first));
        CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;},60000));
    }
    RecordingHistory reader;
    auto q=request(c);q.mode=HistoryRequest::Mode::Catalog;
    QElapsedTimer clock;clock.start();
    const auto all=read(reader,q);
    std::printf("the usual pace of %d runs: listed in %lld ms\n",int(cases.size()),clock.elapsed());
    CHECK(all.error.isEmpty()&&all.runs.size()==2*qsizetype(cases.size()));
    for(const auto& run:all.runs)
        if(run.session==2) {
            const auto& one=cases[size_t(of.value(run.runId))];
            if((run.goesOnFrom==1)!=one.goesOn)std::printf("  %s: %s\n",one.what,one.goesOn?"A BREAK, and it is none":"NO BREAK, and it is one");
            CHECK((run.goesOnFrom==1)==one.goesOn);
        }
}
// Values changed several times with one reading between, or one cycle of a slow line: such a session does not say how often it
// was read, and the nearest one of its connection does. In time it is one line all the way, and a hole among them is one.
void changedOften(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/changed-often.sqlite"));
    // Every so many seconds, in so many portions; and how long nothing came before the fourth change, 0 for none.
    struct Case{const char* what;double step;int portions;double hole;bool lost;};
    const Case cases[]{{"every 0.5 s",0.5,1,0,false},{"every second",1,1,0,false},{"every 5 s",5,1,0,false},{"every minute",60,1,0,false},
        {"cycles of 3.2 s in eight portions",3.2,8,0,false},{"every second, silent for a minute",1,1,60,false},
        {"every second, and the connection lost before the fourth",1,1,0,true}};
    QHash<QString,int> of;
    for(int i=0;i<int(std::size(cases));++i) {
        const auto& one=cases[i];
        c.runId=QUuid::createUuid().toString(QUuid::WithoutBraces);c.startedUtcMs=1000+i*100'000'000LL;of.insert(c.runId,i);
        RecordingStore store;
        CHECK(store.start(c)&&waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
        qint64 sequence=0;double at=0;
        for(int number=1;number<=8;++number) {
            if(number>1) {
                auto next=session(number);next.nativeSession=number>=5&&one.lost?QStringLiteral("another"):c.initialSession.nativeSession;
                next.reason=number==5&&one.lost?QStringLiteral("connection"):QStringLiteral("watchlist");
                CHECK(store.beginSession(next));
            }
            // The first and the last were read often enough to say it; of those between, one reading each.
            for(int cycle=0;cycle<(number==1||number==8?12:1);++cycle) {
                at+=number==5&&cycle==0&&one.hole>0?one.hole:one.step;
                for(int portion=0;portion<one.portions;++portion) {
                    auto f=frame(++sequence,1);f.session=number;f.cycle=number*100+cycle;f.portion=portion;
                    f.completedNs=qint64((at-one.step*0.9*(one.portions-1-portion)/one.portions)*1e9);f.startedNs=f.completedNs-1000;
                    CHECK(store.submit(f)==RecordingStore::Submission::Queued);
                }
            }
        }
        CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;},60000));
    }
    RecordingHistory reader;
    auto q=request(c);q.mode=HistoryRequest::Mode::Catalog;
    const auto all=read(reader,q);
    CHECK(all.error.isEmpty()&&all.runs.size()==8*int(std::size(cases)));
    std::vector<QString> breaks(std::size(cases));
    for(const auto& run:all.runs)
        if(run.session>1&&!run.goesOnFrom)breaks[size_t(of.value(run.runId))].prepend(QString::number(run.session)+QLatin1Char(' '));
    for(size_t i=0;i<std::size(cases);++i) {
        const auto wanted=cases[i].hole>0||cases[i].lost?QStringLiteral("5 "):QString();
        if(breaks[i]!=wanted)std::printf("  %s: breaks before \"%s\", and they are \"%s\"\n",cases[i].what,qPrintable(breaks[i]),qPrintable(wanted));
        CHECK(breaks[i]==wanted);
    }
}
// Who writes a recording is said by the lock beside it. A writer that was killed leaves its own there, and it is no
// writer: not when its number is another program's by now, and not when the folder was copied to another computer. What a
// program of another computer still does nobody here can know, so it is believed while the readings are recent.
void whoWrites(const QString& root)
{
    auto c=context(root,QStringLiteral("devices/source_1/recordings/who-writes.sqlite"));
    c.initialSession.monotonicNs=0;
    {
        RecordingStore store;
        CHECK(store.start(c)&&waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
        for(int i=1;i<=3;++i){auto one=frame(i,1);one.completedNs=i*1'000'000'000LL;one.startedNs=one.completedNs-1;CHECK(store.submit(one)==RecordingStore::Submission::Queued);}
        CHECK(store.stop()&&waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}));
    }
    const auto path=QDir(c.folder).filePath(c.file);
    // Left open, its newest reading so many seconds ago and the one before it so many before that.
    const auto last=[&](int ago,int before=1) {
        Db db(path);
        const auto utc=QDateTime::currentMSecsSinceEpoch()-ago*1000LL;
        db.exec(QStringLiteral("UPDATE runs SET state='open',utc=%1").arg(utc-100'000'000));
        db.exec(QStringLiteral("UPDATE batches SET end_ns=%1 WHERE sequence=3").arg(100'000'000LL*1'000'000));
        db.exec(QStringLiteral("UPDATE batches SET end_ns=%1 WHERE sequence=2").arg((100'000'000LL-before*1000LL)*1'000'000));
    };
    const auto locks=[&](qint64 process,const QString& name,const QString& host) {
        QFile lock(path+QStringLiteral(".lock"));
        const auto text=QStringLiteral("%1\n%2\n%3\na-machine\na-start\n").arg(process).arg(name,host).toUtf8();
        CHECK(lock.open(QIODevice::WriteOnly)&&lock.write(text)==text.size());
    };
    const auto here=QSysInfo::machineHostName(),own=QFileInfo(QCoreApplication::applicationFilePath()).completeBaseName();
    RecordingHistory reader;
    const auto is=[&](const char* what,HistoryWriter wanted) {
        auto q=request(c);q.mode=HistoryRequest::Mode::Catalog;
        const auto result=read(reader,q);
        constexpr const char* words[]={"nobody","this program","another program"};
        if(result.writer!=wanted)std::printf("%s: %s, and it is %s\n",what,words[int(result.writer)],words[int(wanted)]);
        CHECK(result.error.isEmpty()&&result.runs.size()==1&&result.writer==wanted);
    };
    last(5);
    is("no lock",HistoryWriter::None);
    locks(4711,QStringLiteral("logger"),QStringLiteral("another-computer"));
    is("on another computer, a reading five seconds ago",HistoryWriter::Another);
    last(3600);
    is("a folder from another computer, an hour old",HistoryWriter::None);
    last(3600,1800);
    is("on another computer, a reading every half an hour",HistoryWriter::Another);
    last(6*3600,1800);
    is("and that had ended six hours ago",HistoryWriter::None);
    QProcess other;
    other.start(QCoreApplication::applicationFilePath(),{QStringLiteral("--waits")});
    CHECK(other.waitForStarted()&&other.processId()>0);
    locks(other.processId(),own,here);
    is("a program that waits for its device since six hours",HistoryWriter::Another);
    last(5);
    is("the same with readings",HistoryWriter::Another);
    locks(other.processId(),QStringLiteral("killed-long-ago"),here);
    is("another program under the number of a killed one",HistoryWriter::None);
    locks(QCoreApplication::applicationPid(),own,here);
    is("this one",HistoryWriter::ThisProgram);
    locks(other.processId(),own,here);
    other.closeWriteChannel();
    CHECK(other.waitForFinished());
    is("a program that has ended",HistoryWriter::None);
    CHECK(QFile::remove(path+QStringLiteral(".lock")));
}
// A folder deep in the file system records and reads back like any other.
// Its root alone passes MAX_PATH (260), so the database, its lock and every
// sidecar SQLite derives from its name (-wal, -shm, -journal) lie past it on
// Windows. One folder carries characters a URI reads as syntax, and letters
// outside ASCII, so a name handed on as a URI must still be the same path.
void deepFolder(const QString& root)
{
    auto deep = QFileInfo(root).canonicalFilePath() + QStringLiteral("/odd #1 50% & a=b; тека");
    for (int i = 0; deep.size() < 280; ++i)
        deep += QStringLiteral("/deep-recording-folder-") + QString::number(i) + QStringLiteral("-abcdefghijklmnopqrstuvwxyz");
    CHECK(QDir().mkpath(deep));
    const auto parameters = context(deep);
    const auto path = QDir(parameters.folder).filePath(parameters.file);
    CHECK(path.size() > 300);
    const auto report = [](const char* stage, const QString& error) {
        if (!error.isEmpty()) std::fprintf(stderr, "deep folder, %s: %s\n", stage, qPrintable(error));
    };
    RecordingHistory reader;
    // Two runs into the same database in one process: the second finds the
    // first one's lock released, not left behind.
    auto second = parameters;
    second.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    for (const auto& [run, frames] : {std::pair{parameters, 20}, std::pair{second, 5}}) {
        auto query = request(run);
        query.mode = HistoryRequest::Mode::RawRange;
        RecordingStore store;
        CHECK(store.start(run));
        CHECK(waitFor([&]{return store.progress().state!=RecordingStore::State::Starting;}));
        report("start", store.progress().error);
        CHECK(store.progress().state == RecordingStore::State::Recording);
        for (int i = 1; i <= frames; ++i) CHECK(store.submit(frame(i, i)) == RecordingStore::Submission::Queued);
        CHECK(waitFor([&]{return store.progress().committed==frames;}));
        // The write-ahead log and its index sit beside the database under the
        // plain name, and a reader opens the file while the writer holds them.
        CHECK(QFileInfo(path + QStringLiteral("-wal")).isFile() && QFileInfo(path + QStringLiteral("-shm")).isFile());
        const auto live = read(reader, query);
        report("live read", live.error);
        CHECK(live.error.isEmpty() && live.points.size() == frames);
        CHECK(store.stop());
        CHECK(waitFor([&]{const auto state=store.progress().state;
            return state==RecordingStore::State::Finished || state==RecordingStore::State::Failed;}));
        const auto done = store.progress();
        report("stop", done.error);
        // What the user is shown is the plain path, not SQLite's spelling of it.
        CHECK(done.state == RecordingStore::State::Finished && done.committed == frames && done.databasePath == path);
    }
    CHECK(QFileInfo(path).isFile());
    // Nothing beside the database but what SQLite keeps: no lock left behind.
    const auto entries = QDir(QFileInfo(path).absolutePath()).entryList(QDir::Files | QDir::Hidden);
    CHECK(entries.contains(QStringLiteral("history.sqlite")));
    for (const auto& entry : entries)
        CHECK(entry == u"history.sqlite" || entry == u"history.sqlite-wal" || entry == u"history.sqlite-shm");
    for (const auto& [run, frames] : {std::pair{parameters, 20}, std::pair{second, 5}}) {
        auto query = request(run);
        query.mode = HistoryRequest::Mode::RawRange;
        const auto result = read(reader, query);
        report("read", result.error);
        CHECK(result.error.isEmpty() && !result.truncated && result.points.size() == frames);
        for (int i = 0; i < result.points.size(); ++i)
            CHECK(result.points[i].key.sequence == i + 1 && result.points[i].plot == double(i + 1));
    }
    HistoryRequest catalog;
    catalog.mode = HistoryRequest::Mode::Catalog;
    catalog.folder = parameters.folder; catalog.file = parameters.file; catalog.generation = 89;
    const auto series = read(reader, catalog);
    report("catalog", series.error);
    CHECK(series.error.isEmpty() && series.seriesList.size() == 12);
    // Released, the reader holds nothing there: every file of the recording
    // can be removed, past MAX_PATH too, while this reader still lives.
    bool released = false, removed = false;
    reader.reader().release(parameters.folder, [&] {
        released = true;
        removed = QFile::remove(path);
        for (const auto* suffix : {"-wal", "-shm"})
            if (QFileInfo::exists(path + QLatin1String(suffix))) removed = QFile::remove(path + QLatin1String(suffix)) && removed;
    });
    CHECK(waitFor([&] { return released; }) && removed && reader.reader().statistics().open == 0);
    CHECK(QDir(QFileInfo(path).absolutePath()).entryList(QDir::Files | QDir::Hidden).isEmpty());
}

// The persistent reader keeps one worker thread and one connection to a
// database across its queries, checks the schema once and again only when it
// changes, and lets an unused connection go.
void reuse(const RecordingContext& parameters)
{
    const auto original = QDir(parameters.folder).filePath(parameters.file);
    auto copied = parameters;
    copied.file = QStringLiteral("devices/source_1/recordings/reuse.sqlite");
    const auto path = QDir(parameters.folder).filePath(copied.file);
    CHECK(QFile::copy(original, path));
    RecordingHistory history;
    auto& reader = history.reader();
    auto query = request(copied);
    for (int i = 0; i < 60; ++i) {
        query.mode = i % 3 == 0 ? HistoryRequest::Mode::PlotRange
                   : i % 3 == 1 ? HistoryRequest::Mode::RawRange : HistoryRequest::Mode::Nearest;
        query.cursorNs = 10 * i;
        CHECK(read(history, query).error.isEmpty());
    }
    auto statistics = reader.statistics();
    CHECK(statistics.threads == 1 && statistics.connections == 1 && statistics.open == 1 &&
          statistics.schemaChecks == 1 && statistics.queries == 60 && statistics.closed == 0);
    // The file's schema changes, as a later run's upgrade changes it: the next
    // query checks it again, on the same connection.
    {Db db(path); db.exec(QStringLiteral("CREATE INDEX reuse_extra ON samples(status)"));}
    CHECK(read(history, query).error.isEmpty());
    statistics = reader.statistics();
    CHECK(statistics.connections == 1 && statistics.schemaChecks == 2);
    // A file that stops being a recording is refused at once, and its
    // connection closed; the next query opens afresh.
    {Db db(path); db.exec(QStringLiteral("PRAGMA application_id=7"));}
    CHECK(!read(history, query).error.isEmpty() && reader.statistics().open == 0);
    {Db db(path); db.exec(QStringLiteral("PRAGMA application_id=1414287921"));}
    CHECK(read(history, query).error.isEmpty() && reader.statistics().connections == 2);
    // Unused, the connection closes and the file is free: Windows renames
    // only a file nobody holds open.
    reader.setIdleCloseMs(50);
    CHECK(waitFor([&] { return reader.statistics().open == 0; }));
    CHECK(QFile::rename(path, path + QStringLiteral(".aside")) && QFile::rename(path + QStringLiteral(".aside"), path));
    CHECK(read(history, query).error.isEmpty() && reader.statistics().connections == 3 && reader.statistics().threads == 1);
}

// A look at a recording that nobody has open: with its answer the file is free again, and nothing lies beside it that was
// not there. One that is being written is read with what its writer has in the -wal; and a connection that somebody
// uses stays.
void singleLook(const RecordingContext& parameters)
{
    const auto original = QDir(parameters.folder).filePath(parameters.file);
    auto copied = parameters;
    copied.file = QStringLiteral("devices/source_1/recordings/single.sqlite");
    const auto path = QDir(parameters.folder).filePath(copied.file);
    CHECK(QFile::copy(original, path));
    const auto beside = [&] {
        QStringList files;
        for (const auto* suffix : {"-wal", "-shm", "-journal"})
            if (QFileInfo::exists(path + QLatin1String(suffix))) files << QLatin1String(suffix);
        return files;
    };
    HistoryReader reader;
    QObject consumer;
    const auto look = [&](bool once) {
        HistoryRequest catalog;
        catalog.mode = HistoryRequest::Mode::Catalog;
        catalog.folder = copied.folder; catalog.file = copied.file; catalog.generation = 1; catalog.maximumSeries = 1; catalog.once = once;
        std::optional<HistoryResult> answer;
        CHECK(reader.submit(&consumer, catalog, [&](HistoryResult result) { answer = std::move(result); }) != 0);
        CHECK(waitFor([&] { return answer.has_value(); }));
        return *answer;
    };
    const auto first = look(true);
    CHECK(first.error.isEmpty() && !first.runs.isEmpty() && reader.statistics().open == 0 && beside().isEmpty());
    CHECK(QFile::rename(path, path + QStringLiteral(".aside")) && QFile::rename(path + QStringLiteral(".aside"), path));
    // Another run is written into it: its newest answers are in the -wal alone.
    auto second = copied;
    second.runId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    second.startedUtcMs += 3'600'000;
    {
        RecordingStore store;
        CHECK(store.start(second, {4096, 64 * 1024 * 1024}) && waitFor([&] { return store.progress().state == RecordingStore::State::Recording; }));
        CHECK(beside().contains(QStringLiteral("-wal")));
        const auto now = look(true);
        CHECK(now.error.isEmpty() && now.runs.first().runId == second.runId && now.runs.first().state == QStringLiteral("open") && now.runs.size() == first.runs.size() + 1 && reader.statistics().open == 0);
        store.stop(QStringLiteral("over"));
        CHECK(waitFor([&] { return store.progress().state == RecordingStore::State::Finished; }));
    }
    // Where somebody has it open the look takes that connection, and leaves it.
    CHECK(look(false).error.isEmpty() && reader.statistics().open == 1);
    const auto connections = reader.statistics().connections;
    CHECK(look(true).error.isEmpty() && reader.statistics().open == 1 && reader.statistics().connections == connections);
}

// A newer query on the same consumer and lane takes the place of one that has
// not started; cancel() reaches one lane; a consumer gone is not called.
void superseding(const QString& root)
{
    auto parameters = context(root, QStringLiteral("devices/source_1/recordings/busy.sqlite"));
    parameters.initialSession.fields.clear();
    for (quint32 field = 1; field <= 32; ++field)
        parameters.initialSession.fields.push_back({field, QStringLiteral("busy/Value%1").arg(field), RecordedScalar::F64, false});
    {
        RecordingStore store;
        CHECK(store.start(parameters, {4096, 64 * 1024 * 1024}));
        CHECK(waitFor([&]{return store.progress().state==RecordingStore::State::Recording;}));
        for (int i = 1; i <= 4000; ++i) {
            auto f = frame(i, std::sin(i / 30.0));
            f.count = 32;
            for (int row = 1; row < 32; ++row) { f.rows[row] = f.rows[0]; f.rows[row].field = quint32(row + 1); }
            CHECK(waitFor([&]{return store.hasCapacity();}) && store.submit(f) == RecordingStore::Submission::Queued);
        }
        // 4,000 frames of 32 values, each batch of 64 committed to disk: seconds on a slow
        // runner, and longer still under the sanitizers.
        CHECK(store.stop() && waitFor([&]{return store.progress().state==RecordingStore::State::Finished;}, 120000));
    }
    HistoryReader reader;
    QObject first, second, third;
    struct Delivered { const QObject* consumer; quint32 lane; HistoryResult result; };
    std::vector<Delivered> delivered;
    const auto to = [&](const QObject* consumer, quint32 lane) {
        return [&delivered, consumer, lane](HistoryResult result) { delivered.push_back({consumer, lane, std::move(result)}); };
    };
    auto whole = request(parameters);
    whole.buckets = 1; whole.fromNs = 0; whole.throughNs = 50000;
    // Each of these decodes 4,000 rows: the worker is busy with them while
    // the newer requests arrive.
    for (quint32 lane = 0; lane < 4; ++lane) { whole.field = lane + 1; CHECK(reader.submit(&first, whole, to(&first, lane), lane)); }
    auto mine = request(parameters);
    mine.mode = HistoryRequest::Mode::RawRange; mine.maximumPoints = 4; mine.field = 9;
    const auto older = reader.submit(&second, mine, to(&second, 0));
    for (quint32 lane = 4; lane < 8; ++lane) { whole.field = lane + 1; CHECK(reader.submit(&first, whole, to(&first, lane), lane)); }
    mine.field = 10;
    const auto middle = reader.submit(&second, mine, to(&second, 0));
    mine.field = 11;
    const auto newest = reader.submit(&second, mine, to(&second, 0));
    // Another lane of the same consumer is not superseded by them.
    mine.field = 12;
    const auto otherLane = reader.submit(&second, mine, to(&second, 1), 1);
    const auto cancelledLane = reader.submit(&third, mine, to(&third, 1), 1);
    const auto keptLane = reader.submit(&third, mine, to(&third, 2), 2);
    reader.cancel(&third, 1);
    bool goneCalled = false;
    {
        QObject gone;
        CHECK(reader.submit(&gone, mine, [&](HistoryResult) { goneCalled = true; }));
    }
    CHECK(older && middle && newest && otherLane && cancelledLane && keptLane);
    CHECK(waitFor([&] { return delivered.size() == 14; }));
    QCoreApplication::processEvents();
    CHECK(delivered.size() == 14 && !goneCalled);
    const auto find = [&](quint64 token) {
        for (qsizetype i = 0; i < qsizetype(delivered.size()); ++i) if (delivered[size_t(i)].result.token == token) return i;
        return qsizetype(-1);
    };
    for (const auto token : {older, middle}) {
        const auto at = find(token);
        CHECK(at >= 0 && delivered[size_t(at)].result.superseded && delivered[size_t(at)].result.cancelled &&
              delivered[size_t(at)].result.points.isEmpty());
    }
    const auto at = find(newest);
    CHECK(at >= 0 && !delivered[size_t(at)].result.cancelled && !delivered[size_t(at)].result.superseded &&
          delivered[size_t(at)].result.error.isEmpty() && delivered[size_t(at)].result.series.field == 11 &&
          delivered[size_t(at)].result.points.size() == 4);
    // In the place of the oldest: read before the four reads queued after it.
    qsizetype laterReads = 0;
    for (qsizetype i = 0; i < at; ++i)
        laterReads += delivered[size_t(i)].consumer == &first && delivered[size_t(i)].lane >= 4;
    CHECK(laterReads == 0);
    const auto lane1 = find(otherLane), cancelled = find(cancelledLane), kept = find(keptLane);
    CHECK(lane1 >= 0 && !delivered[size_t(lane1)].result.cancelled && delivered[size_t(lane1)].result.lane == 1);
    CHECK(cancelled >= 0 && delivered[size_t(cancelled)].result.cancelled && !delivered[size_t(cancelled)].result.superseded);
    CHECK(kept >= 0 && !delivered[size_t(kept)].result.cancelled && delivered[size_t(kept)].result.error.isEmpty());
    for (const auto& item : delivered)
        if (item.consumer == &first) CHECK(item.result.error.isEmpty() && !item.result.cancelled && item.result.scannedRows == 4000);
    const auto statistics = reader.statistics();
    CHECK(statistics.superseded == 2 && statistics.connections == 1 && statistics.threads == 1);
}

// A query whose consumer died after its result was posted to it is let go when the
// next result is delivered, not when the next query is submitted: what its Delivery
// holds does not wait for a plot that may never ask again.
class CountDeliveries final : public QObject {
public:
    explicit CountDeliveries(QObject& watched) : watched(watched) { watched.installEventFilter(this); }
    int seen = 0;
protected:
    bool eventFilter(QObject* receiver, QEvent* event) override {
        if (receiver == &watched && event->type() == QEvent::MetaCall) ++seen;
        return false;
    }
private:
    QObject& watched;
};
void purgedAtDelivery(const RecordingContext& parameters)
{
    HistoryReader reader;
    CountDeliveries deliveries(reader);
    auto query = request(parameters);
    query.mode = HistoryRequest::Mode::RawRange; query.maximumPoints = 4;
    auto first = std::make_unique<QObject>();
    QObject second;
    auto held = std::make_shared<int>(1);
    const std::weak_ptr<int> watch = held;
    CHECK(reader.submit(first.get(), query, [held](HistoryResult) {}));
    held.reset(); // what is left of it is the Delivery's own
    // Its result reaches the reader and is posted to its consumer, which is not run.
    // (Only the reader's own events are run: a full event loop would run the consumer's too.)
    QElapsedTimer timer; timer.start();
    while (deliveries.seen < 1 && timer.elapsed() < 10000) { QCoreApplication::sendPostedEvents(&reader, QEvent::MetaCall); QThread::msleep(1); }
    CHECK(deliveries.seen == 1);
    bool answered = false;
    CHECK(reader.submit(&second, query, [&answered](HistoryResult) { answered = true; }));
    first.reset();
    const bool stillHeld = !watch.expired();
    CHECK(waitFor([&] { QCoreApplication::processEvents(); return answered; }));
    // The second delivery let go of the first's, with no query submitted since.
    CHECK(stillHeld && watch.expired());
}

// A history destroyed after its result was posted to it and before it ran: valid
// teardown, with no abort in any build and no warning.
void destroyedWithResultPosted(const RecordingContext& parameters)
{
    auto history = std::make_unique<RecordingHistory>();
    CountDeliveries deliveries(history->reader());
    bool finished = false;
    QObject::connect(history.get(), &RecordingHistory::finished, history.get(), [&](const HistoryResult&) { finished = true; });
    auto query = request(parameters);
    query.mode = HistoryRequest::Mode::RawRange; query.maximumPoints = 4;
    CHECK(history->query(query) != 0);
    // Only the reader's events run, so the result is posted to the history and waits there.
    QElapsedTimer timer; timer.start();
    while (deliveries.seen < 1 && timer.elapsed() < 10000) { QCoreApplication::sendPostedEvents(&history->reader(), QEvent::MetaCall); QThread::msleep(1); }
    CHECK(deliveries.seen == 1 && !finished);
    history.reset();
    QCoreApplication::processEvents();
    CHECK(!finished);
}

// Columns hold the same rows as points, in the same order: time, plotted
// value (NaN for a gap or a value that cannot be plotted), break, boundary
// and gap; and the same continuation, bounds and counts.
void columns(const RecordingContext& numeric, const QString& root)
{
    RecordingHistory history;
    int compared = 0;
    const auto same = [&](HistoryRequest query) {
        query.shape = HistoryRequest::Shape::Points;
        const auto points = read(history, query);
        query.shape = HistoryRequest::Shape::Columns;
        const auto columns = read(history, query);
        bool equal = points.error.isEmpty() && columns.error.isEmpty() && columns.points.isEmpty() &&
            points.points.size() == columns.columns.size() && columns.columns.values.size() == columns.columns.size() &&
            columns.columns.flags.size() == columns.columns.size() &&
            points.truncated == columns.truncated && points.scannedRows == columns.scannedRows &&
            points.fromNs == columns.fromNs && points.throughNs == columns.throughNs &&
            points.next.valid == columns.next.valid && points.next.monotonicNs == columns.next.monotonicNs &&
            points.next.sequence == columns.next.sequence && points.next.ordinal == columns.next.ordinal;
        for (qsizetype i = 0; equal && i < points.points.size(); ++i) {
            const auto& point = points.points[i];
            const auto value = columns.columns.values[i];
            const auto flags = columns.columns.flags[i];
            equal = columns.columns.monotonicNs[i] == point.key.monotonicNs &&
                (point.plot ? std::memcmp(&value, &*point.plot, sizeof(double)) == 0 : std::isnan(value)) &&
                bool(flags & HistoryColumns::BreakBefore) == point.breakBefore &&
                bool(flags & HistoryColumns::Boundary) == point.boundary && HistoryColumns::gap(flags) == point.gap;
        }
        ++compared;
        return equal;
    };
    auto query = request(numeric);
    for (const int buckets : {1, 2, 7, 64, 512, 1024})
        for (const auto& [from, through] : {std::pair{qint64(0), qint64(3000)}, std::pair{qint64(495), qint64(1505)}, std::pair{qint64(745), qint64(1210)}}) {
            query.buckets = buckets; query.fromNs = from; query.throughNs = through;
            CHECK(same(query));
        }
    query = request(numeric); query.buckets = 3; query.maximumPoints = 4;
    for (int page = 0; page < 30; ++page) {
        CHECK(same(query));
        query.shape = HistoryRequest::Shape::Points;
        const auto next = read(history, query);
        if (!next.truncated) break;
        query.after = next.next;
    }
    query = request(numeric); query.mode = HistoryRequest::Mode::LatestPlot; query.latestWindowNs = 400;
    CHECK(same(query));
    query = request(numeric); query.mode = HistoryRequest::Mode::RawRange; query.maximumPoints = 16;
    CHECK(same(query));
    // Boolean and enum curves: ordered observations with their boundaries.
    auto categorical = context(root, QStringLiteral("devices/source_1/recordings/boundaries.sqlite"));
    {
        RecordingHistory catalogue;
        HistoryRequest list;
        list.mode = HistoryRequest::Mode::Catalog;
        list.folder = categorical.folder; list.file = categorical.file;
        const auto runs = read(catalogue, list);
        CHECK(runs.error.isEmpty() && !runs.seriesList.isEmpty());
        if (!runs.seriesList.isEmpty()) categorical.runId = runs.seriesList.back().runId;
    }
    for (const qint64 field : {1, 2}) {
        auto q = request(categorical); q.field = field;
        for (const auto& [from, through] : {std::pair{qint64(15), qint64(25)}, std::pair{qint64(35), qint64(45)},
                                            std::pair{qint64(55), qint64(85)}, std::pair{qint64(0), qint64(9)}, std::pair{qint64(0), qint64(200)}}) {
            q.fromNs = from; q.throughNs = through; CHECK(same(q));
        }
        q.mode = HistoryRequest::Mode::LatestPlot; q.latestWindowNs = 5; CHECK(same(q));
    }
    // A cursor answers with its one exact point, whatever the shape.
    query = request(numeric); query.mode = HistoryRequest::Mode::Nearest; query.cursorNs = 1505;
    query.shape = HistoryRequest::Shape::Columns;
    const auto cursor = read(history, query);
    CHECK(cursor.error.isEmpty() && cursor.points.size() == 1 && cursor.columns.isEmpty() && cursor.points[0].plot == -30);
    CHECK(compared >= 30);
}

// release(): every connection under a root closed before done runs; while it
// runs, nothing under that root is read; queued and running queries there
// finish cancelled; afterwards reading resumes.
void releasing(const RecordingContext& parameters)
{
    RecordingHistory history;
    auto& reader = history.reader();
    bool done = false;
    reader.release(parameters.folder, [&] { done = true; });
    CHECK(!done); // never inside the call, even with nothing open
    CHECK(waitFor([&] { return done; }));
    const auto query = request(parameters);
    CHECK(read(history, query).error.isEmpty() && reader.statistics().open == 1);
    // A query asked just before the release finishes cancelled.
    std::optional<HistoryResult> pending;
    QObject context;
    QObject::connect(&history, &RecordingHistory::finished, &context, [&](HistoryResult value) { pending = std::move(value); });
    CHECK(history.query(query) != 0);
    const auto path = QDir(parameters.folder).filePath(parameters.file);
    bool renamed = false, refused = false;
    done = false;
    reader.release(parameters.folder, [&] {
        CHECK(reader.statistics().open == 0);
        renamed = QFile::rename(path, path + QStringLiteral(".aside")) && QFile::rename(path + QStringLiteral(".aside"), path);
        // Asked while released: refused, with the reason.
        RecordingHistory during(&reader);
        std::optional<HistoryResult> result;
        QObject receiver;
        QObject::connect(&during, &RecordingHistory::finished, &receiver, [&](HistoryResult value) { result = std::move(value); });
        CHECK(during.query(query) != 0);
        CHECK(waitFor([&] { return result.has_value(); }));
        refused = result && result->error == QStringLiteral("These recordings are being cleared.");
        done = true;
    });
    CHECK(waitFor([&] { return done && pending.has_value(); }));
    CHECK(renamed && refused && pending && pending->cancelled && pending->points.isEmpty());
    CHECK(read(history, query).error.isEmpty() && reader.statistics().open == 1);
}

int main(int argc,char** argv)
{
    QCoreApplication app(argc,argv);qInstallMessageHandler(messages);
    // Another program, for whoWrites(): it is there until it is let go.
    if(app.arguments().value(1)==QStringLiteral("--waits")){QFile in;return in.open(stdin,QIODevice::ReadOnly)&&in.readAll().isEmpty()?0:1;}
    CHECK(QSqlDatabase::isDriverAvailable(QStringLiteral("QSQLITE")));
    QTemporaryDir root(QDir::currentPath()+QStringLiteral("/history-project-XXXXXX"));CHECK(root.isValid());
    if(!root.isValid())return 1;
    const auto parameters=context(root.path());fixture(parameters);
    const auto databasePath=QDir(parameters.folder).filePath(parameters.file);const auto before=digest(databasePath);
    ranges(parameters);catalogue(parameters);cursor(parameters);refusals(parameters);CHECK(digest(databasePath)==before);live(root.path());declared(root.path());categorical(root.path());categoricalBoundaries(root.path());
    memberCatalogue(root.path());legacyFile(root.path());fullList(root.path());runsApart(root.path());whoWrites(root.path());otherValues(root.path());usualPace(root.path());changedOften(root.path());deepFolder(root.path());
    reuse(parameters);singleLook(parameters);superseding(root.path());purgedAtDelivery(parameters);destroyedWithResultPosted(parameters);columns(parameters,root.path());releasing(parameters);CHECK(digest(databasePath)==before);
    QCoreApplication::processEvents();CHECK(warnings==0);
    std::printf("history-reader: %d checks, %d failures, %d Qt warnings\n",checks,failures,warnings);return failures?1:0;
}
