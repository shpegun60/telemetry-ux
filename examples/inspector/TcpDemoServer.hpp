/*
 * @file TcpDemoServer.hpp
 * @brief Single-client TCP demonstration peer and deterministic loopback fault controls.
 * @author Ruslan Kovtun (shpegun60), codexAi
 * SPDX-License-Identifier: MIT
 */
#ifndef TELEMETRY_EXAMPLES_INSPECTOR_QML_TCP_DEMO_SERVER_HPP
#define TELEMETRY_EXAMPLES_INSPECTOR_QML_TCP_DEMO_SERVER_HPP
#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QVector>
#include <QtNetwork/QHostAddress>
#include <memory>

namespace inspector_qml {

// Application-owned socket port, not a library transport or a hardware model.
// Each connection receives an independent portable Server and native workspace.
// Only one client is accepted at once. All calls belong to its Qt owner thread.
class TcpDemoServer final : public QObject {
public:
	explicit TcpDemoServer(QObject* parent = nullptr);
	~TcpDemoServer() override;
	bool listen(quint16 port = 0, const QHostAddress& address = QHostAddress::LocalHost);
	quint16 port() const noexcept;
	QString errorString() const;
	bool hasClient() const noexcept;
	void close();

	// Controls affect subsequent traffic; replacing Descriptor/path first closes
	// the old connection. The default file table puts a decoy before Descriptor.
	void setReplyFragmentBytes(qsizetype bytes, int intervalMilliseconds = 0);
	void setReplyDelay(int milliseconds);
	void setCloseAfterRequestBytes(qsizetype bytes);
	void setCloseAfterReplyBytes(qsizetype bytes);
	void setDropNextEncodedReply(bool drop = true);
	void setNextFieldReadUnavailable(bool unavailable = true);
	void setPrependPreviousEncodedReply(bool prepend = true);
	void setDescriptorOverride(QByteArray bytes);
	void setDescriptorPath(QString path);
	void setDescriptorChunkBytes(qsizetype bytes);
	void setNextReplyOverride(QByteArray bytes);
	void setWritableDemo(bool writable);
	// Admit a Batch (TBM1) for a Descriptor of this fingerprint: the file
	// table gains /telemetry/session.bin and /telemetry/batch.bin, the
	// capability naming the session the client binds. A check's provider then
	// has a Batch to add to; the demo dispatches no Batch, so such a check
	// never executes one. 0 admits none.
	void setBatchFingerprint(quint64 fingerprint);
	// Serve these bytes as /telemetry/modbus.bin after the Descriptor, as a
	// device built with a Modbus map does (MB-1c); empty serves none. A check
	// writes the map it expects to see joined; it comes last in the file table.
	void setModbusMap(QByteArray bytes);
#ifdef TELEMETRY_TEST_BULK_WRITABLE
	QByteArray lastWritePayload() const;
#endif
	void setRejectWrites(bool reject);
	// Sends these bytes to the client unasked - a whole frame, such as a push
	// no subscription of this connection made (SUB-2) - between replies: at
	// once when none is under way, else when the reply has gone. False with
	// no client.
	bool sendUnprompted(QByteArray bytes);

	quint64 requests() const noexcept;
	quint64 fieldReads() const noexcept;
	quint64 fieldWrites() const noexcept;
	quint64 nativeWrites() const noexcept;
	quint64 nativeCommands() const noexcept;
	quint64 executedCommands() const noexcept;
	quint64 acceptedCommands() const noexcept;
	quint64 nativeServices() const noexcept;
	quint64 serviceCalls() const noexcept;
	quint64 connections() const noexcept;
	quint64 receivedBytes() const noexcept;
	quint64 sentBytes() const noexcept;
	QVector<quint32> resourceReadIndices() const;
	QByteArray descriptor() const;

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
};

} // namespace inspector_qml
#endif // TELEMETRY_EXAMPLES_INSPECTOR_QML_TCP_DEMO_SERVER_HPP
