/*
 * @file DescriptorContent.hpp
 * @brief A descriptor.bin parsed for the viewer: its identity, its counts and its endpoint tree.
 * @author Ruslan Kovtun (shpegun60)
 * SPDX-License-Identifier: MIT
 *
 * The descriptor codec of the Device files viewer: the parser is the SDK's
 * RuntimeSchema - the one a connection uses - and this is the view model the
 * viewer's Descriptor tab shows. Nothing here talks to a device; the bytes
 * come from a downloaded copy or a file on disk.
 */
#ifndef TELEMETRY_UX_DESCRIPTOR_CONTENT_HPP
#define TELEMETRY_UX_DESCRIPTOR_CONTENT_HPP
#pragma once

#include <QtCore/QAbstractItemModel>
#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QVariantList>
#include <Telemetry/UX/LazyTreeModel.hpp>
#include <Telemetry/UX/TreeFilter.hpp>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace telemetry::ux {
// What a descriptor declares about a value beyond its type (DV-2), in the
// words every panel uses; empty for what it does not declare.
struct DescriptorFacts {
	QString unit;        // "V"
	QString range;       // "0 to 300"; an enum's values, "Idle (0), Run (1)"
	QString step;        // "0.5"
	QString defaultText; // "230", "Run (1)"
	QString words;       // all of it as one phrase: "range 0 to 300 V · step 0.5"
};

// Where the schema answers for a value's facts: the path of a Field or of a
// request, an array's members through its first element; within a reply, which
// no path names, the reply's type and the way from it.
struct DescriptorPlace {
	QString path;
	std::uint32_t replyType = 0;
	bool inReply = false;
	// Below an array: the row stands for every element, and an element's
	// default is its own part of the whole, so none is said here.
	bool repeated = false;
};

// A row of the tree.
struct DescriptorNode : TreeLinks<DescriptorNode> {
	// path: groups and the endpoint joined by "/", members by "."
	// ("demo/adc/Config.Gain"), as PathGrammar writes it; a reply's member, which
	// no path names, after " -> ". typeName: the named type the row shows
	// ("adc::Config"), for copies and exports.
	QString name, kind, type, access, path, mark, typeName, shownKind;
	DescriptorPlace place;
	// An endpoint's ID on the wire; none for any other row.
	std::uint32_t id = 0;
	// Made when the row is first shown.
	mutable std::unique_ptr<DescriptorFacts> facts;
	int count = 0;
	// A group's endpoints at any depth below it, by family.
	std::array<int, 3> counts{};
	// The groups below it, at any depth, that hold something.
	int groups = 0;
	// 0 Fields, 1 Commands, 2 Services: the word a count is in.
	int category = 0;
	// The type whose members go below it, and whether they are still to be made.
	std::uint32_t typeId = 0;
	bool expandable = false;
	bool pending() const noexcept { return expandable; }
};

// The descriptor's groups as one tree, as the Device tree draws them (DV-1):
// subgroups first, then a group's Fields, Commands and Services, and the
// members of a struct type below its endpoint; a Service's under two rows,
// Request and Response, as Details names them. Members are made when their row is first
// opened: a descriptor of any size opens at once.
class DescriptorTreeModel final : public LazyTreeModel<DescriptorNode> {
	Q_OBJECT
public:
	enum Role {
		NameRole = Qt::UserRole + 1,
		KindRole,   // "group", "endpoint", "member"; a Service's "request" and "response"
		TypeRole,   // the type in words: "u32", "f32[8]", "struct (3)", "(bool)"
		AccessRole, // a Field's access in words, "read, write"; empty for a call
		CountRole,    // endpoints at any depth below a group
		CategoryRole, // 0 Fields, 1 Commands, 2 Services
		PathRole,     // "group/sub/Endpoint.member[2]", the one path grammar
		AccessMarkRole, // a Field's access as the Device tree marks it: "rw", "r-", "-w", "--"
		// The Device tree's kind for its icon: "group", "value", "struct",
		// "array", "command", "service".
		ShownKindRole,
		// A group's count in its families' words: "7 Fields · 1 Command".
		CountTextRole,
		// What the device declares for a value (DescriptorFacts), and an
		// endpoint's ID, "1:0" and "0x00010000"; empty where there is none.
		UnitRole,
		RangeRole,
		StepRole,
		DefaultRole,
		FactsRole,
		IdTextRole,
		IdWireRole
	};
	Q_ENUM(Role)

	using Node = DescriptorNode;
	explicit DescriptorTreeModel(QObject* parent = nullptr) : LazyTreeModel(parent) {}
	// What the descriptor declares for a row's value; asked once a row.
	std::function<DescriptorFacts(const Node&)> declared;
	QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
	QHash<int, QByteArray> roleNames() const override;
};

class DescriptorContent final : public QObject {
	Q_OBJECT
	Q_PROPERTY(bool valid READ valid CONSTANT)
	Q_PROPERTY(QString problem READ problem CONSTANT)
	// The descriptor's identity, as the connection and values.bin check it.
	Q_PROPERTY(QString fingerprint READ fingerprint CONSTANT)
	// The same in groups of four, for reading: "3F2A 91C0 7BE4 0D11".
	Q_PROPERTY(QString fingerprintGroups READ fingerprintGroups CONSTANT)
	// The header's fields and the file's sections, for the hex view.
	Q_PROPERTY(QVariantList regions READ regions CONSTANT)
	Q_PROPERTY(int fieldCount READ fieldCount CONSTANT)
	Q_PROPERTY(int commandCount READ commandCount CONSTANT)
	Q_PROPERTY(int serviceCount READ serviceCount CONSTANT)
	Q_PROPERTY(int groupCount READ groupCount CONSTANT)
	Q_PROPERTY(int typeCount READ typeCount CONSTANT)
	// "4 Fields in 2 groups · 3 Commands · 1 Service · 23 types"
	Q_PROPERTY(QString summary READ summary CONSTANT)
	// The tree as shown: everything, or what Find keeps. Its indexes are the
	// ones the methods below take.
	Q_PROPERTY(QAbstractItemModel* endpoints READ endpoints CONSTANT)
public:
	// Why bytes are not a descriptor this program reads - the files-only
	// card's list (doc/DEVICE_FILES.md in the client): empty, too large, a
	// version it does not read, ending early at a byte, a fingerprint that
	// does not match the content, a limit this program reads past (groups
	// nested deeper than its ceiling, a name or a path longer, the format's
	// own counts); anything else is bytes not laid out as a descriptor, at the
	// byte where that shows when the header says it.
	struct Problem {
		// OldMinor: a descriptor v3.0 (header minor 0), which the SDK no longer reads.
		enum Kind { None, Empty, TooLarge, Version, EndsEarly, Fingerprint, Layout, Limit, OldMinor };
		Kind kind = None;
		// The byte: where the file ends early, or where its layout breaks; -1 when not known.
		qint64 at = -1;
		// The file's size (TooLarge) or the version it says (Version).
		qint64 value = 0;
	};
	// Reads bytes as the SDK's RuntimeSchema does, the header first; None when they parse.
	static Problem check(const QByteArray& bytes);
	// The problem as a sentence's end, after a colon: "its fingerprint does
	// not match its content". Empty for None. No status numbers.
	static QString phrase(const Problem& problem);

	// Parses bytes with the SDK's RuntimeSchema; invalid() with problem() - the
	// phrase of check() - when they are not a descriptor this SDK reads.
	explicit DescriptorContent(const QByteArray& bytes, QObject* parent = nullptr);
	~DescriptorContent() override;

	bool valid() const noexcept { return valid_; }
	QString problem() const { return problem_; }
	QString fingerprint() const { return fingerprint_; }
	QString fingerprintGroups() const;
	QVariantList regions() const { return regions_; }
	// Find: what matches (by name or path, ignoring case), its parents and
	// everything below it; empty shows everything again. Returns the matches,
	// a match inside a match not counted.
	Q_INVOKABLE int setFilter(const QString& text);
	// Whether the shown row matches Find itself, not only through a child.
	Q_INVOKABLE bool matches(const QModelIndex& index) const;
	// Whether the last Find stopped at a bound: there may be more matches
	// than it showed.
	Q_INVOKABLE bool findLimited() const noexcept { return findLimited_; }
	// The bounds Find stops at, in words, for the view to say why.
	Q_INVOKABLE QString findLimitText() const;
	// After a copy that stopped at maxCopiedRows, what the view says about it
	// (the copied text ends saying so too); empty after a whole copy.
	Q_INVOKABLE QString copyNote() const;
	// A shown node's path, its row (name, type, access, unit, range, step,
	// default and ID with tabs), or the node with everything below it as
	// "text" (indented), "json" (nested by name) or "tsv" (a title line, then
	// path, kind, type, access, typeName and the same five). Empty for an
	// index that is not one of endpoints' current rows.
	Q_INVOKABLE QString pathOf(const QModelIndex& index) const;
	// What a shown row is, for the view's strip and menu: {path, endpoint, name,
	// kind, shownKind, type, mark, idText, idWire, facts, countText, watchable,
	// plottable}; endpoint is the path of the endpoint the row belongs to, a
	// group's own; watchable, that path is a value of a Field that can be read
	// (no row below an array is one); plottable, such a value with a number in
	// it (a bool or an enum is drawn as one). Empty for an index that is not one
	// of endpoints' current rows.
	Q_INVOKABLE QVariantMap about(const QModelIndex& index) const;
	Q_INVOKABLE QString rowOf(const QModelIndex& index) const;
	Q_INVOKABLE QString textOf(const QModelIndex& index, const QString& format) const;
	// Everything shown, the same three ways.
	Q_INVOKABLE QString textOfAll(const QString& format) const;
	int fieldCount() const noexcept { return counts_[0]; }
	int commandCount() const noexcept { return counts_[1]; }
	int serviceCount() const noexcept { return counts_[2]; }
	int groupCount() const noexcept { return groups_; }
	int typeCount() const noexcept { return types_; }
	QString summary() const;
	QAbstractItemModel* endpoints() { return &shown_; }

	// Bounds that keep a large descriptor quick: the members Find looks at,
	// and the rows a copy writes (the copy then says it was cut short).
	static constexpr std::size_t maxFindVisits = 500000;
	static constexpr std::size_t maxFindMatches = 10000;
	static constexpr std::size_t maxFindRows = 100000;
	static constexpr std::size_t maxCopiedRows = 500000;

	// Whether a device path names the descriptor: the protocol's own file.
	static bool names(const QString& devicePath);
	// The header's fields and the sections after it, from the bytes alone.
	static QVariantList headerRegions(std::span<const std::byte> bytes);

private:
	struct Schema;
	using Node = DescriptorTreeModel::Node;
	// The node a shown index stands for, or null for any other index.
	const Node* nodeOf(const QModelIndex& index) const;
	// A row's members, made when it is first opened.
	void populate(Node& node);
	// A Service's Request and Response rows, each where its type has members.
	void addSections(Node& service, std::uint32_t responseType);
	// Makes the rows Find matches, and the way to them.
	void openMatches(const QString& text);
	// The first line of a copy as TSV.
	static QString tsvHeader();

	bool valid_ = false, findLimited_ = false;
	mutable bool copyCut_ = false;
	QString problem_, fingerprint_;
	QVariantList regions_;
	int counts_[3] = {0, 0, 0};
	int groups_ = 0, types_ = 0;
	// The parsed descriptor, kept: members are made from it as rows open.
	std::unique_ptr<Schema> schema_;
	// Categories, groups and endpoints, made once; members as they are opened.
	DescriptorTreeModel tree_;
	TreeFilter shown_;
};
} // namespace telemetry::ux
#endif
