// Actual installed providers and SDK clients against a persistent native Model. MIT.
import assert from 'node:assert/strict';
import {spawn} from 'node:child_process';
import {readFile} from 'node:fs/promises';
import {createInterface} from 'node:readline';
import {DynamicClient} from 'telemetry-sdk/dynamic';
import {parseDescriptor} from 'telemetry-sdk/runtime';
import {EncodedBackend, Status} from 'telemetry-sdk/client';
import {createDynamicProvider} from 'telemetry-ux/web';
const options =
    Object.fromEntries(Array.from({length : (process.argv.length - 2) / 2},
                                  (_, i) => [process.argv[2 + i * 2], process.argv[3 + i * 2]]));
assert.deepEqual(Object.keys(options).sort(), [ '--descriptor', '--device' ]);
const descriptor = await readFile(options['--descriptor']);
const schema = parseDescriptor(descriptor);
const fingerprint = '0x' + schema.fingerprint.toString(16).padStart(16, '0');
const config = schema.fields.find(row => row.name === 'Config');
let checks = 0;

function eq(a, b)
{
	checks++;
	assert.deepEqual(a, b);
}

{
	const mode = 'dynamic';
	let clockNow = 0;
	// Explicit owner-driven SDK time: wall-clock/event-loop load never chooses
	// whether a test times out before or after transport handoff.
	const clock = {now : () => clockNow, setTimeout : () => undefined, clearTimeout : () => {}};
	const peer = spawn(options['--device'], [], {stdio : [ 'pipe', 'pipe', 'pipe' ]});
	let waiter, errors = '', frames = 0, hold, release, nextReadTransform, nextManyTransform, nextReply, lastWrittenPayload, lastReply;
	let writes = 0;
	peer.stderr.on('data', x => errors += x);
	createInterface({input : peer.stdout}).on('line', line => {
		assert(waiter);
		const w = waiter;
		waiter = undefined;
		w(line);
	});
	const exit = new Promise(resolve => peer.on('exit', resolve));
	const backend = EncodedBackend.fromExchange(async packet => {
		frames++;
		if (packet[6] === 1) {
			++writes;
			lastWrittenPayload = new Uint8Array(packet.subarray(32));
		}
		const data = await new Promise(resolve => {
			waiter = resolve;
			peer.stdin.write(Buffer.from(packet).toString('hex') + '\n');
		});
		if (hold)
			await new Promise(resolve => release = resolve);
		const reply = new Uint8Array(Buffer.from(data, 'hex'));
		lastReply = reply;
		if (packet[6] === 4 && nextReadTransform) {
			const transform = nextReadTransform;
			nextReadTransform = undefined;
			// The real peer has already produced a correlated, successful
			// response. Replace only selected valid float representations.
			eq(reply[7], 0);
			eq(reply[28], 0);
			transform(reply.subarray(32));
		}
		if (packet[6] === 5 && nextManyTransform) {
			const transform = nextManyTransform;
			nextManyTransform = undefined;
			transform(reply);
		}
		if (nextReply) {
			const other = nextReply(reply);
			nextReply = undefined;
			return other;
		}
		return reply;
	}, {readMany : true, batch : true});
	// The device's answer, as a refusal with that number in that byte: 7 is what its router says, 28 what the application does. It has no value.
	const refuses = (place, number) => {
		nextReply = reply => {
			const other = reply.slice(0, 32);
			other.fill(0, 20, 24);
			other[7] = other[28] = 0;
			other[place] = number;
			return other;
		};
	};
	const unknown = number => 'the device reported an error this program does not know (number ' + number + ')';
	const maybe = ': it may have been done', verify = ' / Verify the device before a manual retry';
	const client = new DynamicClient({backend, clock, timeoutMs : 1000, maxPending : 1});
	eq(client.admit(schema, descriptor.subarray(0, 64), 17), Status.Ok);
	const configId = config.id;
	const presentation = {format: 'telemetry-presentation', version: 1,
		fingerprint, entries: [
			{category: 1, id: configId, role: 'value', path: [], label: 'Configuration'},
			{category: 1, id: configId, role: 'value', path: ['large'], label: 'Exact counter',
			 unit: 'ticks', minimum: '-9223372036854775808', maximum: '18446744073709551615'},
			{category: 1, id: configId, role: 'value', path: ['nested','matrix',1,1], label: 'Nested sample'}
		]};
	const make = overlay => createDynamicProvider({client, presentation: overlay});
	const p = make(presentation);
	eq(frames, 0); // Loading hints never reads a device or admits a new client.
	eq(p.snapshot().endpoints.find(row => row.id === configId && row.category === 1).presentation.label, 'Configuration');
	const dormant = make({...presentation, fingerprint: '0x0000000000000000'});
	eq(dormant.snapshot().endpoints.find(row => row.id === configId && row.category === 1).presentation, {});
	eq(make().snapshot().endpoints.find(row => row.id === configId && row.category === 1).presentation, {});
	presentation.entries[1].label = 'Caller changed its object';
	let events = 0;
	const unsubscribe = p.subscribe(() => events++);

	function endpoint(name, category = 1)
	{
		return p.snapshot().endpoints.find(row => row.name === name && row.category === category);
	}

	async function done(provider = p)
	{
		for (let i = 0; provider.snapshot().busy && i < 1000; i++)
			await new Promise(resolve => setTimeout(resolve, 1));
		eq(provider.snapshot().busy, false);
	}

	eq(p.snapshot().current, true);
	eq(p.snapshot().writesEnabled, false);
	eq(p.snapshot().endpoints.length, 14);
	eq(p.select(endpoint('Config').key), true);
	eq(p.refresh(), true);
	await done();
	let rows = p.rows().rows;
	eq(rows.find(row => row.name === 'large').text, '18446744073709551615');
	eq(rows.find(row => row.name === 'large').presentation.label, 'Exact counter');
	eq(rows.find(row => row.name === 'large').presentation.maximum, '18446744073709551615');
	eq(rows.find(row => row.name === 'negative').presentation, {});
	eq(rows.find(row => row.name === 'negative').text, '-9223372036854775808');
	eq(rows.find(row => row.name === 'zero').text, '-0');
	eq(rows.find(row => row.name === 'mode').text, '-123');

	// Presentation state and windows contain immutable primitives, never a DTO.
	const state = p.snapshot();
	eq(Object.isFrozen(state), true);
	eq(Object.isFrozen(state.endpoints), true);
	eq('value' in state, false);
	eq('draft' in state, false);
	eq('response' in state, false);
	eq(Object.isFrozen(p.rows().rows[0].path), true);
	eq(p.rows([], {offset : 0, limit : 1}).rows.length, 1);
	eq(p.rows([], {offset : 999, limit : 128}).rows.length, 0);
	assert.throws(() => p.rows([], {limit : 129}), TypeError);
	checks++;
	eq(p.select(endpoint('ReadOnly').key), true);
	eq(p.refresh(), true);
	await done();
	eq(p.beginEdit(), false);
	eq(p.select(endpoint('Counters').key), true);
	eq(p.refresh(), true);
	await done();
	eq(p.snapshot().selected.id, 65536);
	eq(p.select(endpoint('Config').key), true);
	eq(p.refresh(), true);
	await done();
	eq(p.beginEdit(), false);
	eq(p.setWritesEnabled(true), true);
	eq(p.beginEdit(), true);

	const oldRevision = p.snapshot().revision;
	eq(p.setText([ 'gain' ], '7', oldRevision - 1), false);
	eq(p.setText([ 'missing' ], '7', oldRevision), false);
	eq(p.snapshot().revision, oldRevision);
	eq(p.setText([ 'gain' ], '4.25', oldRevision), true);
	// Real core capacity refusal before an event-loop activation preserves both
	// existing Field snapshot and draft. No fake result or backend is involved.
	const bound = client.bind('FieldRead', 0).endpoint;
	const externalRead = client.read(bound);
	assert(externalRead.requestId > 0);
	checks++;
	eq(p.refresh(), false);
	eq(p.snapshot().hasValue, true);
	eq(p.snapshot().hasDraft, true);
	await externalRead;
	await Promise.resolve();
	eq(p.snapshot().outcomes.read.status, Status.QueueFull);
	let reentry = 0;
	let reentryResults;
	const stopReentry = p.subscribe(() => {
		reentry++;
		reentryResults = [
			p.select(endpoint('Config').key), p.refresh(), p.beginEdit(), p.setWritesEnabled(false)
		];
	});
	eq(p.setWritesEnabled(true), true);
	eq(reentry, 1);
	for (const result of reentryResults)
		eq(result, false);
	stopReentry();
	eq(p.setText([ 'large' ], '18446744073709551616', p.snapshot().revision), false);
	eq(p.rows([], {source : 'draft'}).rows.find(row => row.name === 'large').text,
	   '18446744073709551616');
	eq(p.snapshot().actions.apply, false);
	eq(p.setText([ 'large' ], '18446744073709551615', p.snapshot().revision), true);
	eq(p.setText([ 'gain' ], '15', p.snapshot().revision), true);
	eq(p.apply(), true);
	await done();
	eq(p.rows().rows.find(row => row.name === 'gain').text, '10');
	eq(p.snapshot().outcomes.write.succeeded, true);
	eq(p.snapshot().outcomes.write.name, 'Ok');
	eq(p.snapshot().outcomes.write.display, 'Applied');
	eq(p.snapshot().outcomes.readback.succeeded, true);
	eq(p.snapshot().hasDraft, false);

	// Float wire representations are valid input, including signaling NaNs.
	// Edit another leaf through the real provider and inspect the actual
	// FieldWrite packet before the native Model consumes it. The provider
	// must not quiet an untouched NaN or lose a signed zero.
	// A struct's members lie one after another on the wire.
	const configType = schema.types[config.typeId];
	const offset = name => {
		let at = 0;
		for (const member of configType.members) {
			if (member.name === name)
				return at;
			at += schema.types[member.typeId].wireBytes;
		}
		throw Error('No member ' + name);
	};
	const f32Offset = offset('f32'), f64Offset = offset('zero'), gainOffset = offset('gain');
	const profiles = [
		{f32 : 0x7fc12345, f64 : 0x7ff8123456789abcn, text : 'NaN'},
		{f32 : 0xffc12345, f64 : 0xfff8123456789abcn, text : 'NaN'},
		{f32 : 0x7fa12345, f64 : 0x7ff0123456789abcn, text : 'NaN'},
		{f32 : 0xffa12345, f64 : 0xfff0123456789abcn, text : 'NaN'},
		{f32 : 0, f64 : 0n, text : '0'}, {f32 : 0x80000000, f64 : 0x8000000000000000n, text : '-0'}
	];

	async function floatDraft(profile)
	{
		let original;
		nextReadTransform = payload => {
			const view = new DataView(payload.buffer, payload.byteOffset, payload.byteLength);
			view.setUint32(f32Offset, profile.f32, true);
			view.setBigUint64(f64Offset, profile.f64, true);
			original = new Uint8Array(payload);
		};
		eq(p.refresh(), true);
		await done();
		eq(nextReadTransform, undefined);
		eq(p.snapshot().hasValue, true);
		eq(p.beginEdit(), true);
		return original;
	}

	async function applied(expected)
	{
		lastWrittenPayload = undefined;
		const before = writes;
		eq(p.apply(), true);
		await done();
		eq(writes, before + 1);
		eq(lastWrittenPayload, expected);
		eq(p.snapshot().outcomes.write.succeeded, true);
		eq(p.snapshot().outcomes.readback.succeeded, true);
		eq(p.snapshot().hasDraft, false);
	}

	for (const [index, profile] of profiles.entries()) {
		const original = await floatDraft(profile);
		const draftRows = p.rows([], {source : 'draft'}).rows;
		eq(draftRows.find(row => row.name === 'f32').text, profile.text);
		eq(draftRows.find(row => row.name === 'zero').text, profile.text);
		eq(p.setText([ 'gain' ], '6.25', p.snapshot().revision), true);
		const expected = new Uint8Array(original);
		new DataView(expected.buffer).setFloat64(gainOffset, 6.25, true);
		if (index === 0) {
			// QueueFull must retain the draft's original wire seed as well
			// as its visible text. The unrelated typed read uses the same FIFO.
			const before = writes;
			const read = client.read(bound);
			eq(read.requestId > 0, true);
			eq(p.apply(), false);
			eq(p.snapshot().hasDraft, true);
			eq(writes, before);
			await read;
			await Promise.resolve();
			eq(p.snapshot().outcomes.write.status, Status.QueueFull);
		} else if (index === 1) {
			// A subsequent Refresh owns a new snapshot; it cannot silently
			// replace the already edited draft's original base bytes.
			nextReadTransform = payload => {
				new DataView(payload.buffer, payload.byteOffset, payload.byteLength)
				    .setUint32(f32Offset, 0x7fa54321, true);
			};
			eq(p.refresh(), true);
			await done();
			eq(p.snapshot().hasDraft, true);
			eq(p.rows([], {source : 'draft'}).rows.find(row => row.name === 'gain').text, '6.25');
		}
		await applied(expected);
		const written = new DataView(lastWrittenPayload.buffer);
		eq(written.getUint32(f32Offset, true), profile.f32);
		eq(written.getBigUint64(f64Offset, true), profile.f64);
	}
	// Changed leaves must use their new canonical values, while the other
	// float still keeps its original signaling-NaN representation.
	for (const changed of ['f32', 'zero']) {
		const original = await floatDraft(profiles[3]);
		eq(p.setText([ changed ], changed === 'f32' ? '1.5' : '2.5', p.snapshot().revision), true);
		const expected = new Uint8Array(original), view = new DataView(expected.buffer);
		if (changed === 'f32')
			view.setFloat32(f32Offset, 1.5, true);
		else
			view.setFloat64(f64Offset, 2.5, true);
		await applied(expected);
	}
	const positiveZero = await floatDraft(profiles[4]);
	eq(p.setText([ 'f32' ], '-0', p.snapshot().revision), true);
	eq(p.setText([ 'zero' ], '-0', p.snapshot().revision), true);
	const negativeZero = new Uint8Array(positiveZero), zeroView = new DataView(negativeZero.buffer);
	zeroView.setUint32(f32Offset, 0x80000000, true);
	zeroView.setBigUint64(f64Offset, 0x8000000000000000n, true);
	await applied(negativeZero);
	eq(p.select(endpoint('Accepted', 2).key), true);
	eq(p.snapshot().hasDraft, true);
	eq(p.rows([], {source : 'draft'}).kind, 'void');
	eq(p.execute(), true);
	await done();
	eq(p.snapshot().outcomes.command.accepted, true);
	eq(p.snapshot().outcomes.command.name, 'Ok');
	eq(p.snapshot().outcomes.command.display, 'Accepted');
	eq(p.snapshot().outcomes.command.executed, false);
	// Of a write or a call nobody knows whether it was done where the number is of a device made later than this page, nor where the router
	// says 6 to 8, for it says so also when the Command has run. What has a name is a refusal, and none of them is sent again by itself.
	for (const [place, number, display, inDoubt] of [
		     [ 7, 12, unknown(12) + maybe, true ], [ 28, 200, unknown(200) + maybe, true ],
		     [ 7, 8, 'Dispatch: InternalError' + maybe, true ], [ 7, 4, 'Dispatch: NotFound', false ],
		     [ 28, 7, 'Failed', false ]
	     ]) {
		const sent = frames;
		refuses(place, number);
		eq(p.execute(), true);
		await done();
		const said = p.snapshot().outcomes.command;
		eq([ said.display, said.inDoubt, said.succeeded, frames - sent ], [ display, inDoubt, false, 1 ]);
	}
	eq(p.select(endpoint('Ping', 3).key), true);
	refuses(28, 9);
	eq(p.call(), true);
	await done();
	eq([ p.snapshot().outcomes.service.display, p.snapshot().outcomes.service.inDoubt ], [ unknown(9) + maybe, true ]);
	eq(p.select(endpoint('Config').key), true);
	// A reading changes nothing: there it is a refusal like any other.
	refuses(7, 12);
	eq(p.refresh(), true);
	await done();
	eq([ p.snapshot().outcomes.read.display, p.snapshot().outcomes.read.inDoubt ], [ unknown(12), false ]);
	eq(p.refresh(), true);
	await done();
	eq(p.beginEdit(), true);
	eq(p.setText([ 'gain' ], p.rows().rows.find(row => row.name === 'gain').text, p.snapshot().revision), true);
	refuses(28, 12);
	eq(p.apply(), true);
	await done();
	eq([ p.snapshot().outcomes.write.display, p.snapshot().outcomes.write.inDoubt ], [ unknown(12) + maybe, true ]);
	eq(p.select(endpoint('Echo', 3).key), true);
	eq(p.setText([ 'gain' ], '-1', p.snapshot().revision), true);
	eq(p.call(), true);
	await done();
	eq(p.snapshot().outcomes.service.status, 0);
	eq(p.snapshot().outcomes.service.name, 'Ok');
	eq(p.snapshot().outcomes.service.display, 'InvalidArgument');
	eq(p.snapshot().outcomes.service.endpointStatus, 1);
	eq(p.snapshot().outcomes.service.succeeded, false);
	assert.match(p.snapshot().error, /InvalidArgument/);
	checks++;
	eq(p.select(endpoint('Empty', 3).key), true);
	eq(p.call(), true);
	await done();
	eq(p.rows([], {source : 'response'}).kind, 'struct');
	eq(p.rows([], {source : 'response'}).available, true);
	eq(p.rows([], {source : 'response'}).total, 0);
	eq(p.select(endpoint('Ping', 3).key), true);
	eq(p.call(), true);
	await done();
	eq(p.rows([], {source : 'response'}).kind, 'void');
	eq(p.rows([], {source : 'response'}).available, false);
	eq(p.select(endpoint('Config').key), true);
	eq(p.refresh(), true);
	await done();
	eq(p.beginEdit(), true);
	eq(p.setText([ 'nested', 'matrix', 1, 1 ], '-15', p.snapshot().revision), true);
	eq(p.rows([ 'nested', 'matrix', 1 ], {source : 'draft'}).rows[1].text, '-15');
	eq(p.rows([ 'nested', 'matrix', 1 ], {source : 'draft'}).rows[1].presentation.label, 'Nested sample');
	hold = true;
	eq(p.apply(), true);
	for (let i = 0; !release && i < 1000; i++)
		await new Promise(resolve => setTimeout(resolve, 1));
	assert(release);
	p.invalidate();
	eq(p.snapshot().current, false);
	eq(p.sync(), false);
	eq(p.snapshot().hasDraft, false);
	eq(p.snapshot().hasValue, false);
	hold = false;
	release();
	await done();
	eq(p.snapshot().outcomes.write.succeeded, true);
	eq(p.snapshot().outcomes.write.valueStatus, 'Stale');
	eq(p.snapshot().outcomes.write.historical, true);
	eq(p.rows().rows.length, 0);
	eq(p.snapshot().writesEnabled, false);
	eq(p.setWritesEnabled(true), false);
	// Reuse the same provider and real SDK client. No new presentation owner can
	// accidentally hide a permission carried across admission.
	async function readmit(session) {
		const previous = client.session;
		client.invalidate();
		const ack = await new Promise(resolve => {
			waiter = resolve;
			peer.stdin.write('session ' + session + '\n');
		});
		eq(JSON.parse(ack).session, session);
		eq(client.confirmQuiescence({session : previous, txReleased : true,
		                            oldFramesExcluded : true, remoteSessionClosed : true}), true);
		eq(client.admit(schema, descriptor.subarray(0, 64), session), Status.Ok);
	}
	await readmit(18);
	eq(p.sync(), true);
	eq(p.snapshot().writesEnabled, false);
	const beforePermission = frames;
	for (const category of [1, 2, 3]) {
		eq(p.select(p.snapshot().endpoints.find(row => row.category === category).key), true);
		eq(p.apply(), false);
		eq(p.execute(), false);
		eq(p.call(), false);
	}
	eq(frames, beforePermission);
	eq(p.setWritesEnabled(true), true);
	eq(p.sync(), true);
	eq(p.snapshot().writesEnabled, true); // Same-session sync preserves the user's opt-in.
	await readmit(19); // Direct replacement, with no provider.invalidate() notification.
	eq(p.setWritesEnabled(true), false);
	eq(p.sync(), true);
	eq(p.snapshot().writesEnabled, false);
	eq(frames, beforePermission);
	eq(p.setWritesEnabled(true), true); // Explicit permission in the new admission works.
	eq(p.snapshot().outcomes.write.historical, true);

	// Watchlist uses the same actual SDK client and native Encoded dispatcher.
	// The host discovers TRM1 explicitly, drives time, and opts into fallback.
	eq(p.snapshot().watch.rows.length, 0);
	const watchBefore = frames;
	eq(p.addWatch(endpoint('Config').key), false); // Aggregate DTO is not a scalar Field.
	eq(p.addWatch(endpoint('Wide').key), true);
	eq(p.addWatch(endpoint('Signed').key), true);
	eq(p.addWatch(endpoint('Mode').key), true);
	eq(p.addWatch(endpoint('Unavailable').key), true);
	eq(p.addWatch(endpoint('Wide').key), false);
	eq(frames, watchBefore);
	eq(p.refreshWatch(), false); // No capability: never silently fan out.
	eq(frames, watchBefore);
	eq(p.snapshot().watch.active, false);
	const capability = new Uint8Array(Buffer.from(await new Promise(resolve => {
		waiter = resolve;
		peer.stdin.write('readmany\n');
	}), 'hex'));
	eq(capability.length, 24);
	const originalCapability = new Uint8Array(capability);
	eq(p.setReadManyCapability(new Uint8Array(23)), false);
	for (const invalid of [new Uint8Array(24), (() => {
		const copy = new Uint8Array(capability);
		new DataView(copy.buffer).setUint32(12, 18, true);
		return copy;
	})(), (() => {
		const copy = new Uint8Array(capability);
		copy[16] ^= 1;
		return copy;
	})()]) {
		eq(p.setReadManyCapability(invalid), true);
		eq(p.refreshWatch(), false); // SDK owns validation, before physical handoff.
		eq(frames, watchBefore);
	}
	eq(p.setReadManyCapability(capability), true);
	capability.fill(0); // The provider owns its immutable session-local copy.
	eq(p.refreshWatch(), true);
	await done();
	eq(frames, watchBefore + 1);
	eq(p.snapshot().watch.rows.map(row => [row.status, row.text]), [
		['Ok', '18446744073709551615'], ['Ok', '-9223372036854775808'],
		['Ok', '-123'], ['Unavailable', '']
	]);
	eq(Object.isFrozen(p.snapshot().watch), true);
	eq(Object.isFrozen(p.snapshot().watch.rows[0]), true);
	const knownRows = p.snapshot().watch.rows;
	const competing = client.read(client.bind('FieldRead', 0).endpoint);
	eq(p.refreshWatch(), false);
	await competing;
	await done();
	eq(p.snapshot().watch.rows, knownRows); // QueueFull did not retire valid readings.
	eq(p.snapshot().watch.active, false);
	// One that is not there for a reason of a device made later than this page: the others are, and the reading goes on.
	nextManyTransform = reply => reply[reply.length - 4] = 255;
	eq(p.refreshWatch(), true);
	await done();
	eq(p.snapshot().watch.rows.map(row => [row.status, row.text]), [
		['Ok', '18446744073709551615'], ['Ok', '-9223372036854775808'], ['Ok', '-123'], ['Error 255', '']
	]);
	eq(p.snapshot().watch.status, 'ReadMany complete - 4 Fields');
	// A malformed final item must not leave an earlier value visible. The SDK
	// validates the whole response before the provider publishes any watched row.
	nextManyTransform = reply => reply[reply.length - 3] = 1;
	eq(p.refreshWatch(), true);
	await done();
	eq(nextManyTransform, undefined);
	eq(p.snapshot().watch.rows.every(row => row.status === 'Stale' && row.text === ''), true);
	eq(p.setReadManyCapability(originalCapability), true);
	eq(p.refreshWatch(), true);
	await done();
	eq(p.snapshot().watch.rows[0].text, '18446744073709551615');
	eq(p.select(endpoint('Config').key), true);
	eq(p.refresh(), true);
	await done();
	eq(p.beginEdit(), true);
	eq(p.setWatchInterval(0), false);
	eq(p.setWatchInterval(0.5), false);
	eq(p.setWatchInterval(60001), false);
	eq(p.setWatchInterval(1), true);
	eq(p.setWatchInterval(99), true);
	eq(p.setWatchInterval(100), true);
	eq(p.setWatchInterval(Infinity), false);
	eq(p.startWatch(NaN), false);
	const pollingBefore = frames;
	hold = true;
	release = undefined;
	eq(p.startWatch(0), true);
	for (let i = 0; !release && i < 1000; ++i)
		await new Promise(resolve => setTimeout(resolve, 1));
	eq(typeof release, 'function');
	eq(frames, pollingBefore + 1);
	for (const tick of [100, 200, 300, 500])
		eq(p.tickWatch(tick), false);
	eq(p.refreshWatch(), false);
	eq(p.clearWatch(), false);
	eq(p.setWatchIndividual(true), false);
	eq(p.setWatchInterval(1000), false);
	eq(p.removeWatch(endpoint('Wide').key), false);
	eq(p.refresh(), false); // No foreground action races the accepted cycle.
	eq(p.setText(['gain'], '9', p.snapshot().revision), false);
	eq(p.rows([], {source : 'draft'}).rows.every(row => !row.editable), true);
	eq(client.pendingCount, 1);
	hold = false;
	release();
	await done();
	eq(p.snapshot().watch.running, true);
	eq(p.tickWatch(599), false);
	eq(p.tickWatch(600), true);
	await done();
	eq(frames, pollingBefore + 2); // Missed ticks were skipped, not queued.
	eq(p.stopWatch(), true);
	eq(p.snapshot().watch.active, false);
	eq(p.rows([], {source : 'draft'}).rows.find(row => row.name === 'gain').editable, true);
	eq(p.tickWatch(1000), false);
	// Navigation between polling cycles changes selection but cannot prepare
	// request arguments while Watchlist is active. It must still publish once.
	eq(p.startWatch(1000), true);
	await done();
	eq(p.snapshot().watch.running, true);
	eq(p.snapshot().watch.pending, false);
	const navigationFrames = frames;
	for (const [name, category] of [['Accepted', 2], ['Echo', 3]]) {
		const beforeEvents = events, chosen = endpoint(name, category);
		eq(p.select(chosen.key), true);
		eq(events, beforeEvents + 1);
		eq(p.snapshot().selected.key, chosen.key);
		eq(p.snapshot().hasDraft, false);
		eq(frames, navigationFrames);
	}
	eq(p.stopWatch(), true);
	for (const [name, category] of [['Accepted', 2], ['Echo', 3]]) {
		eq(p.select(endpoint(name, category).key), true);
		eq(p.snapshot().hasDraft, true);
		eq(frames, navigationFrames); // Explicit navigation/initialization is local.
	}
	// Restore the original Field draft used by the following mutation checks.
	eq(p.select(endpoint('Config').key), true);
	eq(p.refresh(), true);
	await done();
	eq(p.beginEdit(), true);
	eq(p.removeWatch(endpoint('Unavailable').key), true);
	eq(p.removeWatch(endpoint('Mode').key), true);
	eq(p.addWatch(endpoint('Unavailable').key), true);
	eq(p.addWatch(endpoint('Mode').key), true); // Unavailable is deliberately not the last item.
	eq(p.setWatchIndividual(true), true);
	const individualBefore = frames;
	eq(p.refreshWatch(), true);
	await done();
	eq(frames, individualBefore + 4);
	eq(p.snapshot().watch.rows.map(row => row.text),
	   ['18446744073709551615', '-9223372036854775808', '', '-123']);
	eq(p.snapshot().watch.rows.map(row => row.status), ['Ok', 'Ok', 'Unavailable', 'Ok']);
	for (const place of [7, 28]) {
		refuses(place, 12);
		eq(p.refreshWatch(), true);
		await done();
		eq(p.snapshot().watch.rows.map(row => row.status), ['Error 12', 'Ok', 'Unavailable', 'Ok']);
	}
	// Any accepted foreground mutation retires watch values, even when those
	// particular scalar getters might happen to be unchanged on this device.
	eq(p.apply(), true);
	eq(p.snapshot().watch.rows.every(row => row.status === 'Stale' && row.text === ''), true);
	await done();
	eq(p.snapshot().outcomes.write.succeeded, true);
	// Stop cannot release the accepted transport request early. Mutation of
	// selection membership stays forbidden until its completion has drained.
	hold = true;
	release = undefined;
	eq(p.startWatch(1000), true);
	for (let i = 0; !release && i < 1000; ++i)
		await new Promise(resolve => setTimeout(resolve, 1));
	eq(typeof release, 'function');
	eq(p.stopWatch(), true);
	eq(p.snapshot().watch.active, true);
	eq(p.snapshot().watch.pending, true);
	eq(p.clearWatch(), false);
	const stoppedFrames = frames;
	hold = false;
	release();
	await done();
	eq(p.snapshot().watch.active, false);
	eq(frames, stoppedFrames); // Stop prevents the rest of the Individual cycle.
	// Session invalidation hides cached values immediately and rejects the old
	// completion. It does not publish values from a borrowed late RX response.
	hold = true;
	release = undefined;
	eq(p.refreshWatch(), true);
	for (let i = 0; !release && i < 1000; ++i)
		await new Promise(resolve => setTimeout(resolve, 1));
	eq(typeof release, 'function');
	p.invalidate();
	eq(p.snapshot().watch.rows.every(row => row.status === 'Stale' && row.text === ''), true);
	eq(p.setReadManyCapability(new Uint8Array(24)), false);
	hold = false;
	release();
	await done();
	eq(p.snapshot().watch.rows.every(row => row.text === ''), true);
	eq(p.snapshot().watch.active, false);
	await readmit(20);
	eq(p.sync(), true);
	eq(p.snapshot().watch.rows.length, 0);
	eq(p.addWatch(endpoint('Wide').key), true);
	eq(p.setWatchIndividual(false), true);
	const newSessionFrames = frames;
	eq(p.refreshWatch(), false); // TRM1 from session 19 was retired.
	eq(frames, newSessionFrames);
	eq(p.clearWatch(), true);

	// Mixed Batch is one real SDK request, not a client-side fan-out. Repeated
	// IDs are ordered items; the UI never promises rollback or exactly once.
	eq(p.snapshot().batch.items.length, 0);
	eq(p.executeBatch(), false);
	const beforeBatch = frames;
	eq(p.select(endpoint('ReadOnly').key), true);
	eq(p.snapshot().batch.addOperations, ['read']);
	eq(p.addBatch('write'), false);
	eq(p.addBatch('command'), false);
	eq(p.addBatch('read', endpoint('Wide').key), true);
	const wideItem = p.snapshot().batch.selectedKey;
	eq(p.rows([], {source : 'batchDraft'}).available, false);
	eq(p.setBatchText([], '7', p.snapshot().revision), false);
	eq(p.addBatch('read', endpoint('Signed').key), true);
	const signedItem = p.snapshot().batch.selectedKey;
	eq(p.snapshot().batch.canExecute, true); // Read-only Batch needs no mutation opt-in.
	eq(p.executeBatch(), false); // TBM1 is independent from TRM1.
	eq(frames, beforeBatch);
	const batchCapability = new Uint8Array(Buffer.from(await new Promise(resolve => {
		waiter = resolve;
		peer.stdin.write('mixedbatch\n');
	}), 'hex'));
	eq(batchCapability.length, 24);
	// A frame of 65536, the most the browser's transport takes, less its header.
	const announced = new DataView(batchCapability.buffer);
	eq([announced.getUint16(8, true), announced.getUint16(10, true)], [65504, 65504]);
	const originalBatchCapability = new Uint8Array(batchCapability);
	eq(p.setBatchCapability(new Uint8Array(23)), false);
	eq(p.setBatchCapability(new Uint8Array(24)), true);
	eq(p.executeBatch(), false);
	await done();
	eq(frames, beforeBatch);
	eq(p.snapshot().batch.items.length, 2);
	eq(p.setBatchCapability(batchCapability), true);
	batchCapability.fill(0);
	eq(p.executeBatch(), true);
	await done();
	eq(frames, beforeBatch + 1);
	eq(p.snapshot().batch.items.map(item => item.outcome.succeeded), [true, true]);
	eq(p.rows([], {source : 'batchResponse'}).rows[0].text, '-9223372036854775808');
	eq(p.selectBatch(wideItem), true);
	eq(p.rows([], {source : 'batchResponse'}).rows[0].text, '18446744073709551615');
	const priorBatchValue = p.rows([], {source : 'batchResponse'});
	const batchCompeting = client.read(client.bind('FieldRead', 0).endpoint);
	eq(p.executeBatch(), false);
	await batchCompeting;
	await done();
	eq(p.snapshot().batch.outcome.name, 'QueueFull');
	eq(p.rows([], {source : 'batchResponse'}), priorBatchValue);
	eq(p.snapshot().batch.items.map(item => item.outcome.succeeded), [true, true]);
	eq(p.selectBatch(signedItem), true);
	eq(p.moveBatch(signedItem, -1), true);
	eq(p.snapshot().batch.items.map(item => item.key), [signedItem, wideItem]);
	eq(p.moveBatch(signedItem, 1), true);
	eq(p.moveBatch(wideItem, -1), false);
	eq(p.clearBatch(), true);
	eq(p.selectBatch(wideItem), false);
	eq(p.addBatch('write', endpoint('Config').key), true);
	const writeItem = p.snapshot().batch.selectedKey;
	eq(p.rows([], {source : 'batchDraft'}).rows.find(row => row.name === 'large').text, '0');
	eq(p.setBatchText(['gain'], '15', p.snapshot().revision), true);
	eq(p.setBatchText(['large'], '18446744073709551615', p.snapshot().revision), true);
	eq(p.setBatchText(['negative'], '-9223372036854775808', p.snapshot().revision), true);
	eq(p.setBatchText(['mode'], '-123', p.snapshot().revision), true);
	eq(p.setBatchText(['nested', 'matrix', 1, 1], '-15', p.snapshot().revision), true);
	eq(p.addBatch('read', endpoint('Config').key), true);
	const configReadItem = p.snapshot().batch.selectedKey;
	eq(p.addBatch('command', endpoint('Accepted', 2).key), true);
	eq(p.rows([], {source : 'batchDraft'}).kind, 'void');
	eq(p.addBatch('service', endpoint('Echo', 3).key), true);
	const echoItem = p.snapshot().batch.selectedKey;
	eq(p.setBatchText(['gain'], '6.25', p.snapshot().revision), true);
	eq(p.snapshot().batch.canExecute, false);
	eq(p.executeBatch(), false);
	eq(p.setWritesEnabled(true), true);
	eq(p.selectBatch(writeItem), true);
	const beforeInvalid = frames;
	eq(p.setBatchText(['large'], '18446744073709551616', p.snapshot().revision), false);
	eq(p.rows([], {source : 'batchDraft'}).rows.find(row => row.name === 'large').text,
	   '18446744073709551616');
	eq(p.executeBatch(), false);
	eq(frames, beforeInvalid);
	eq(p.setBatchText(['large'], '18446744073709551615', p.snapshot().revision), true);
	const mixedBefore = frames;
	hold = true;
	release = undefined;
	eq(p.executeBatch(), true);
	for (let i = 0; !release && i < 1000; ++i)
		await new Promise(resolve => setTimeout(resolve, 1));
	eq(typeof release, 'function');
	eq(p.snapshot().batch.pending, true);
	eq(p.clearBatch(), false);
	eq(p.removeBatch(writeItem), false);
	eq(p.moveBatch(writeItem, 1), false);
	eq(p.selectBatch(echoItem), false);
	eq(p.setBatchText(['gain'], '7', p.snapshot().revision), false);
	eq(p.rows([], {source : 'batchDraft'}).rows.every(row => !row.editable), true);
	eq(p.refreshWatch(), false);
	eq(p.executeBatch(), false);
	eq(client.pendingCount, 1);
	hold = false;
	release();
	await done();
	eq(frames, mixedBefore + 1);
	eq(p.snapshot().batch.items.map(item => item.status), ['Applied', 'Read completed', 'Accepted', 'Ok']);
	eq(p.snapshot().batch.items[2].outcome.accepted, true);
	eq(p.snapshot().batch.items[2].outcome.executed, false);
	eq(p.selectBatch(configReadItem), true);
	eq(p.rows([], {source : 'batchResponse'}).rows.find(row => row.name === 'gain').text, '10');
	eq(p.rows([], {source : 'batchResponse'}).rows.find(row => row.name === 'large').text, '18446744073709551615');
	eq(p.rows([], {source : 'batchResponse'}).rows.find(row => row.name === 'large').presentation.label, 'Exact counter');
	eq(p.selectBatch(echoItem), true);
	eq(p.rows([], {source : 'batchResponse'}).rows.find(row => row.name === 'gain').text, '6.25');
	lastReply.fill(0);
	eq(p.rows([], {source : 'batchResponse'}).rows.find(row => row.name === 'gain').text, '6.25');
	eq(p.selectBatch(writeItem), true);
	eq(p.rows([], {source : 'batchDraft'}).rows.find(row => row.name === 'gain').text, '15');
	eq(p.rows([], {source : 'batchResponse'}).available, false);
	eq(p.clearBatch(), true);
	eq(p.addBatch('read', endpoint('Unavailable').key), true);
	eq(p.addBatch('service', endpoint('Echo', 3).key), true);
	eq(p.setBatchText(['gain'], '-1', p.snapshot().revision), true);
	eq(p.addBatch('command', endpoint('Reset', 2).key), true);
	eq(p.addBatch('service', endpoint('Ping', 3).key), true);
	const pingItem = p.snapshot().batch.selectedKey;
	eq(p.addBatch('service', endpoint('Empty', 3).key), true);
	const emptyItem = p.snapshot().batch.selectedKey;
	eq(p.executeBatch(), true);
	await done();
	eq(p.snapshot().batch.items.map(item => item.status), ['Dispatch: Unavailable', 'InvalidArgument', 'Executed', 'Ok', 'Ok']);
	// A step with a number that nobody here knows, and a Batch whose answer as a whole leaves it open.
	nextReply = reply => {
		const second = 32 + 2 + 12;
		eq([ reply[second + 4], reply[second + 6] ], [ 3, 1 ]);
		reply[second + 6] = 77;
		return reply;
	};
	eq(p.executeBatch(), true);
	await done();
	eq(p.snapshot().batch.items.map(item => item.status), ['Dispatch: Unavailable', unknown(77) + maybe + verify, 'Executed', 'Ok', 'Ok']);
	refuses(7, 12);
	eq(p.executeBatch(), true);
	await done();
	eq(p.snapshot().batch.status, unknown(12) + maybe + verify);
	eq(p.executeBatch(), true);
	await done();
	eq(p.selectBatch(pingItem), true);
	eq(p.snapshot().batch.hasResponse, false);
	eq(p.rows([], {source : 'batchResponse'}).kind, 'void');
	eq(p.selectBatch(emptyItem), true);
	eq(p.snapshot().batch.hasResponse, true);
	eq(p.rows([], {source : 'batchResponse'}).kind, 'struct');
	eq(p.rows([], {source : 'batchResponse'}).available, true);
	eq(p.rows([], {source : 'batchResponse'}).total, 0);
	// Bounded 32-item execution deliberately permits repeated IDs.
	eq(p.clearBatch(), true);
	for (let index = 0; index < 32; ++index)
		eq(p.addBatch('read', endpoint('Wide').key), true);
	eq(p.addBatch('read', endpoint('Wide').key), false);
	const maximumBefore = frames;
	eq(p.executeBatch(), true);
	await done();
	eq(frames, maximumBefore + 1);
	eq(p.snapshot().batch.items.length, 32);
	eq(p.snapshot().batch.items.every(item => item.outcome.succeeded), true);
	// A stale schema cannot erase a checked operation outcome or expose values.
	eq(p.clearBatch(), true);
	eq(p.addBatch('command', endpoint('Accepted', 2).key), true);
	eq(p.addBatch('service', endpoint('Inspect', 3).key), true);
	hold = true;
	release = undefined;
	eq(p.executeBatch(), true);
	for (let i = 0; !release && i < 1000; ++i)
		await new Promise(resolve => setTimeout(resolve, 1));
	eq(typeof release, 'function');
	p.invalidate();
	eq(p.snapshot().batch.pending, true);
	eq(p.rows([], {source : 'batchResponse'}).available, false);
	hold = false;
	release();
	await done();
	eq(p.snapshot().batch.items[0].outcome.accepted, true);
	eq(p.snapshot().batch.items[0].outcome.historical, true);
	eq(p.snapshot().batch.items[1].outcome.valueStatus, 'Stale');
	eq(p.snapshot().batch.outcome.historical, true);
	eq(p.rows([], {source : 'batchResponse'}).available, false);
	await readmit(21);
	eq(p.sync(), true);
	eq(p.snapshot().batch.items.length, 0);
	eq(p.snapshot().batch.outcome.historical, true);
	eq(p.addBatch('read', endpoint('Wide').key), true);
	const noReplayBefore = frames;
	eq(p.executeBatch(), false); // Old TBM1 was retired; no replay after new admission.
	eq(frames, noReplayBefore);
	eq(p.setBatchCapability(originalBatchCapability), true);
	eq(p.executeBatch(), false); // SDK rejects a capability from the previous session.
	await done();
	eq(frames, noReplayBefore);
	eq(p.clearBatch(), true);
	const currentBatchCapability = new Uint8Array(Buffer.from(await new Promise(resolve => {
		waiter = resolve;
		peer.stdin.write('mixedbatch\n');
	}), 'hex'));
	eq(p.setBatchCapability(currentBatchCapability), true);
	eq(p.addBatch('command', endpoint('Reset', 2).key), true);
	eq(p.setWritesEnabled(true), true);
	hold = true;
	release = undefined;
	const uncertainBefore = frames;
	eq(p.executeBatch(), true);
	for (let i = 0; !release && i < 1000; ++i)
		await new Promise(resolve => setTimeout(resolve, 1));
	eq(typeof release, 'function'); // Actual request handoff and peer execution occurred.
	p.invalidate();
	client.invalidate();
	clockNow = 999;
	client.process();
	await Promise.resolve();
	eq(p.snapshot().batch.pending, true);
	clockNow = 1000;
	client.process();
	await done();
	eq(p.snapshot().batch.outcome.name, 'OutcomeUnknown');
	eq(p.snapshot().batch.outcome.historical, true);
	eq(p.snapshot().batch.items[0].status.includes('OutcomeUnknown'), true);
	eq(p.snapshot().batch.items[0].outcome, undefined); // No invented executed prefix.
	eq(p.executeBatch(), false);
	hold = false;
	release();
	await new Promise(resolve => setTimeout(resolve, 0));
	eq(frames, uncertainBefore + 1);
	await readmit(22);
	eq(p.sync(), true);
	eq(p.snapshot().batch.items.length, 0);
	eq(p.snapshot().batch.outcome.name, 'OutcomeUnknown');
	eq(p.snapshot().batch.outcome.historical, true);
	eq(frames, uncertainBefore + 1); // Reconnection never replays the mutation.
	unsubscribe();
	client.close();
	peer.stdin.end();
	eq(await exit, 0);
	eq(errors, '');
	assert(events > 0);
	checks++;
	console.log(JSON.stringify({mode, checks, frames}));
}
console.log(JSON.stringify({passed : true, checks}));
