/*
 * @file LazyTreeModel.hpp
 * @brief One lazy tree model for the file viewers: rows made as they are first opened.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The JSON, Descriptor and Values viewers each show a tree whose children are
 * made when their row is first opened (a file of megabytes opens at once).
 * What they share is here: the nodes' links, the model's structure, `fetchMore`
 * calling `populate`, and `append`. What is each one's own stays in its class:
 * how a node is read (`data`), its role names and what `populate` makes.
 * Rows are only ever added; no index into the tree goes stale.
 *
 * A node derives from TreeLinks<Node> and says whether its children are still
 * to be made: `bool pending() const`. A model derives from LazyTreeModel<Node>
 * and carries its own Q_OBJECT. Qt only.
 */
#ifndef TELEMETRY_UX_LAZY_TREE_MODEL_HPP
#define TELEMETRY_UX_LAZY_TREE_MODEL_HPP
#pragma once

#include <QtCore/QAbstractItemModel>
#include <QtCore/QByteArray>
#include <QtCore/QHash>
#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace telemetry::ux {
// The links every node has: its place among its parent's children, its
// parent and its children.
template<class Node>
struct TreeLinks {
	int row = 0;
	Node* parent = nullptr;
	std::vector<std::unique_ptr<Node>> children;
};

// The roles the JSON and Values trees share, so the same row draws both, and
// their names in QML.
struct TreeRoles {
	enum Role {
		NameRole = Qt::UserRole + 1,
		KindRole,         // JSON: "object", "array", "string", "number", "bool", "null", "range"; Values: "group", "field", "member", "element", "range"
		TypeRole,         // the type in words: "u32", "array, 600 items"
		ValueRole,        // a scalar as text; empty for a struct or a group
		UnavailableRole,  // the device served this Field without a value (JSON: never)
		ChangedRole,      // differs from the snapshot shown before (JSON: never)
		CountRole,        // Fields in a group (JSON: never)
		PathRole,         // "group/sub/Field.member[2]", "config.items[3].name"
		NumericRole,      // a number: shown right-aligned
		FindRole,         // what Find looks in besides the path; none for a range
		ChangedFieldsRole // a group's Fields the latest snapshot changed (JSON: never)
	};
	static QHash<int, QByteArray> commonNames()
	{
		return {{NameRole, "name"},   {KindRole, "kind"},         {TypeRole, "typeText"},
		        {ValueRole, "value"}, {UnavailableRole, "unavailable"}, {ChangedRole, "changed"},
		        {CountRole, "count"}, {PathRole, "path"},           {NumericRole, "numeric"},
		        {ChangedFieldsRole, "changedFields"}};
	}
};

template<class Node>
class LazyTreeModel : public QAbstractItemModel {
public:
	using NodeType = Node;

	explicit LazyTreeModel(QObject* parent = nullptr) : QAbstractItemModel(parent), root_(std::make_unique<Node>()) {}

	void setRoot(std::unique_ptr<Node> root)
	{
		this->beginResetModel();
		root_ = std::move(root);
		this->endResetModel();
	}
	// The row an index of this model names; null for any other index.
	const Node* nodeAt(const QModelIndex& index) const noexcept
	{
		return index.isValid() && index.model() == this ? node(index) : nullptr;
	}
	Node& root() noexcept { return *root_; }
	// Makes a row's children the first time it is opened.
	std::function<void(Node&)> populate;
	// Appends made rows below a node.
	void append(Node& under, std::vector<std::unique_ptr<Node>> rows)
	{
		if (rows.empty())
			return;
		const auto first = static_cast<int>(under.children.size());
		this->beginInsertRows(indexOf(under), first, first + static_cast<int>(rows.size()) - 1);
		for (auto& row : rows) {
			row->parent = &under;
			row->row = static_cast<int>(under.children.size());
			under.children.push_back(std::move(row));
		}
		this->endInsertRows();
	}

	bool hasChildren(const QModelIndex& parentIndex = {}) const override
	{
		const auto* owner = node(parentIndex);
		return owner && (!owner->children.empty() || owner->pending());
	}
	bool canFetchMore(const QModelIndex& parentIndex) const override
	{
		const auto* owner = node(parentIndex);
		return owner && owner->pending() && owner->children.empty();
	}
	void fetchMore(const QModelIndex& parentIndex) override
	{
		if (auto* owner = node(parentIndex); owner && canFetchMore(parentIndex) && populate)
			populate(*owner);
	}
	QModelIndex index(int row, int column, const QModelIndex& parentIndex = {}) const override
	{
		const auto* owner = node(parentIndex);
		if (!owner || column != 0 || row < 0 || row >= static_cast<int>(owner->children.size()))
			return {};
		return this->createIndex(row, 0, owner->children[static_cast<std::size_t>(row)].get());
	}
	QModelIndex parent(const QModelIndex& child) const override
	{
		const auto* at = child.isValid() ? node(child) : nullptr;
		if (!at || !at->parent || at->parent == root_.get())
			return {};
		return this->createIndex(at->parent->row, 0, at->parent);
	}
	int rowCount(const QModelIndex& parentIndex = {}) const override
	{
		const auto* owner = node(parentIndex);
		return owner ? static_cast<int>(owner->children.size()) : 0;
	}
	int columnCount(const QModelIndex& = {}) const override { return 1; }

protected:
	// The row of an index; the root for none.
	Node* node(const QModelIndex& index) const noexcept
	{
		return index.isValid() ? static_cast<Node*>(index.internalPointer()) : root_.get();
	}
	// The row of a valid index; null for none, for a model's `data`.
	const Node* rowAt(const QModelIndex& index) const noexcept
	{
		return index.isValid() ? node(index) : nullptr;
	}
	QModelIndex indexOf(const Node& at) const
	{
		return &at == root_.get() ? QModelIndex{} : this->createIndex(at.row, 0, const_cast<Node*>(&at));
	}
	Node* rootNode() const noexcept { return root_.get(); }

private:
	std::unique_ptr<Node> root_;
};
} // namespace telemetry::ux
#endif
