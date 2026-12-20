// The defaults of DeviceTree's index members, computed from the model's roles
// (UX-4b). MIT.
#include "DeviceTree.hpp"
#include <QtCore/QHash>

namespace telemetry::ux {

namespace {
// The role number of a name; -1 when the model names none such.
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
constexpr int walkDepthLimit = 64;
} // namespace

QVariant DeviceTree::roleValue(const QModelIndex& index, const char* role) const
{
	const auto* model = endpoints();
	const int number = roleNumber(model, role);
	return index.isValid() && index.model() == model && number >= 0 ? model->data(index, number) : QVariant{};
}

QString DeviceTree::pathOf(const QModelIndex& index) const
{
	const auto* model = endpoints();
	if (!index.isValid() || index.model() != model)
		return {};
	const QString own = roleValue(index, "path").toString();
	if (!own.isEmpty())
		return own;
	QStringList names;
	for (auto at = index; at.isValid() && names.size() < walkDepthLimit; at = at.parent())
		names.prepend(roleValue(at, "name").toString());
	return names.join(QLatin1Char('/'));
}

bool DeviceTree::isGroup(const QModelIndex& index) const
{
	const auto* model = endpoints();
	if (!index.isValid() || index.model() != model || model->rowCount(index) <= 0)
		return false;
	return !roleValue(index, "isEndpoint").toBool() && !roleValue(index, "previewChild").toBool();
}

QModelIndex DeviceTree::walk(const QStringList& names, bool groupOnly)
{
	auto* model = endpoints();
	if (!model || names.isEmpty())
		return {};
	const int nameRole = roleNumber(model, "name");
	if (nameRole < 0)
		return {};
	QModelIndex at;
	for (const auto& name : names) {
		QModelIndex next;
		for (int row = 0;; ++row) {
			// A Field's values come in batches: fetch while the name is not among them.
			if (row >= model->rowCount(at)) {
				if (!model->canFetchMore(at))
					break;
				model->fetchMore(at);
				if (row >= model->rowCount(at))
					break;
			}
			const auto child = model->index(row, 0, at);
			if (model->data(child, nameRole).toString() == name) {
				next = child;
				break;
			}
		}
		if (!next.isValid())
			return {};
		at = next;
	}
	return !groupOnly || isGroup(at) ? at : QModelIndex{};
}

QModelIndex DeviceTree::indexOfPath(const QString& names)
{
	return names.isEmpty() ? QModelIndex{} : walk(names.split(QLatin1Char('/')), false);
}

QModelIndex DeviceTree::indexOfGroupPath(const QString& path)
{
	if (path.isEmpty())
		return {};
	// Segments split at every "/" a backslash does not escape, then unescaped.
	QStringList names;
	QString segment;
	for (qsizetype i = 0; i < path.size(); ++i) {
		const QChar c = path.at(i);
		if (c == QLatin1Char('\\') && i + 1 < path.size())
			segment += path.at(++i);
		else if (c == QLatin1Char('/')) {
			names.append(segment);
			segment.clear();
		} else
			segment += c;
	}
	names.append(segment);
	return walk(names, true);
}

} // namespace telemetry::ux
