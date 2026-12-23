// The defaults of WatchValues that need more than a return value (UX-4d). MIT.
#include "WatchValues.hpp"
#include "WatchRows.hpp"

namespace telemetry::ux {

namespace {
int roleNumber(const QAbstractItemModel* model, const char* name)
{
	if (!model)
		return -1;
	const auto roles = model->roleNames();
	for (auto at = roles.cbegin(); at != roles.cend(); ++at)
		if (at.value() == name)
			return at.key();
	return -1;
}
} // namespace

QVariantMap WatchValues::refused()
{
	return {{QStringLiteral("status"), QStringLiteral("refused")}, {QStringLiteral("message"), QString{}}};
}

void WatchValues::follow() const
{
	auto* model = rows();
	if (model == followed_.data())
		return;
	if (followed_)
		QObject::disconnect(followed_, nullptr, this, nullptr);
	followed_ = model;
	if (!model)
		return;
	const auto tell = [this] { Q_EMIT const_cast<WatchValues*>(this)->changed(); };
	connect(model, &QAbstractItemModel::rowsInserted, this, tell);
	connect(model, &QAbstractItemModel::rowsRemoved, this, tell);
	connect(model, &QAbstractItemModel::modelReset, this, tell);
	connect(model, &QAbstractItemModel::layoutChanged, this, tell);
}

QObject* WatchValues::shown() const
{
	follow();
	auto* model = rows();
	if (!shown_) {
		// The facet owns it: it lives as long as the backend does.
		shown_ = new WatchRows(const_cast<WatchValues*>(this));
		shown_->setSource(model);
	} else if (shown_->source() != model) {
		shown_->setSource(model);
	}
	return shown_;
}

QVariantMap WatchValues::checkPath(const QString& text) const
{
	Q_UNUSED(text)
	return refused();
}

QVariantMap WatchValues::addPaths(const QStringList& lines)
{
	Q_UNUSED(lines)
	return refused();
}

QVariantMap WatchValues::removeRows(const QVariantList& rows)
{
	Q_UNUSED(rows)
	return refused();
}

QStringList WatchValues::paths() const
{
	QStringList out;
	const auto* model = rows();
	const int name = roleNumber(model, "name");
	if (!model || name < 0)
		return out;
	for (int row = 0; row < model->rowCount(); ++row)
		out << model->index(row, 0).data(name).toString();
	return out;
}

int WatchValues::rowOf(const QString& path) const
{
	return paths().indexOf(path);
}

QVariantMap WatchValues::setTreeWatched(const QVariantList& indexes, bool watched)
{
	Q_UNUSED(indexes)
	Q_UNUSED(watched)
	return refused();
}

QVariantMap WatchValues::addTreeRows(const QVariantList& indexes)
{
	Q_UNUSED(indexes)
	return refused();
}

QVariantMap WatchValues::completionCheck(int target, const QString& text) const
{
	if (target == PathCompletionSource::Watchlist)
		return checkPath(text);
	return refused();
}

} // namespace telemetry::ux
