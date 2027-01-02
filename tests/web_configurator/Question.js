/* The question before a Command, a Service or a Batch is sent, over a provider of this check's own. MIT. */
import {mountConfigurator} from 'telemetry-ux/web';

export async function runQuestionChecks()
{
	let checks = 0;
	const check = (condition, message) => {
		++checks;
		if (!condition)
			throw new Error('Question check ' + checks + ': ' + message);
	};
	const endpoint = (category, id, catalog, name, ask) => Object.freeze(
	    {key : category + ':' + id, category, id, catalog, name, ...(ask === undefined ? {} : {ask : Object.freeze({text : ask})})});
	const endpoints = Object.freeze([
		endpoint(2, 0, 'pump', 'Reset', 'All settings go back to the factory\'s.'), endpoint(2, 1, 'pump', 'Trip', ''),
		endpoint(2, 2, 'fan', 'Trip', '\u202eThe fan stops. <img src=x>'), endpoint(2, 3, 'control', 'Start'),
		endpoint(3, 0, 'pump', 'SelfTest', 'Ten seconds without readings.')
	]);
	const sent = [], listeners = new Set();
	const may = {refresh : false, beginEdit : false, cancelEdit : false, apply : false, execute : true, call : true};
	const noBatch = Object.freeze({items : Object.freeze([]), selectedKey : '', active : false, pending : false, status : '',
		canAdd : false, addOperations : Object.freeze([]), canExecute : false, hasDraft : false, hasResponse : false});
	let state = Object.freeze({mode : 'dynamic', current : true, session : 7, endpoints, selected : endpoints[0], busy : false,
		writesEnabled : true, revision : 1, requestRevision : 1, hasValue : false, hasDraft : false, hasResponse : false, dirty : false, error : '',
		outcomes : Object.freeze({}), batch : noBatch, actions : Object.freeze(may)});
	const publish = changes => {
		state = Object.freeze({...state, ...changes, revision : state.revision + 1});
		for (const listener of [...listeners])
			listener(state);
	};
	const note = name => () => {
		sent.push(name);
		return true;
	};
	const no = () => false;
	const provider = {
		snapshot : () => state,
		subscribe(listener) {
		    listeners.add(listener);
		    return () => listeners.delete(listener);
		},
		rows : path => Object.freeze({path : Object.freeze([...(path ?? []) ]), total : 0, offset : 0, kind : null, available : false, rows : Object.freeze([])}),
		execute : note('execute'), call : note('call'), executeBatch : note('batch'),
		select : no, setText : no, refresh : no, beginEdit : no, cancelEdit : no, apply : no, setWritesEnabled : no, invalidate : no, sync : no
	};
	const batchOf = rows => Object.freeze({...noBatch, canExecute : true, items : Object.freeze(rows.map((row, index) => Object.freeze({
		key : 'i' + index, endpointKey : row.key, category : row.category, name : row.name, catalog : row.catalog,
		operation : row.category === 2 ? 'command' : 'service', status : 'Draft', requestRevision : 1, ...(row.ask ? {ask : row.ask} : {})
	})))});
	const host = document.createElement('section');
	document.body.append(host);
	let view;
	try {
		view = mountConfigurator(host, {provider});
		const dialog = host.querySelector('[data-role="question"]');
		const words = () => dialog.open ? [ ...dialog.querySelectorAll('h3, p') ].map(each => each.textContent) : [];
		const press = action => host.querySelector('[data-action="' + action + '"]').click();
		// Nobody has read it in the first half second.
		const read = () => new Promise(resolve => setTimeout(resolve, 520));
		const answer = async button => {
			await read();
			dialog.querySelector('[data-question="' + button + '"]').click();
		};
		const said = () => host.querySelector('[data-role="error"]').textContent;
		const gone = (why, message) => check(!dialog.open && said() === 'Not run: ' + why, message + ': ' + JSON.stringify(said()));
		const is = (title, text, message) => check(words()[0] === title && words()[1] === text, message + ': ' + JSON.stringify(words()));

		press('execute');
		is('Run Reset?', 'All settings go back to the factory\'s.', 'A Command, with the device\'s own sentence');
		check(document.activeElement === dialog.querySelector('[data-question="cancel"]') && !sent.length, 'Cancel has the keys, and nothing is sent');
		for (const button of ['run', 'cancel'])
			dialog.querySelector('[data-question="' + button + '"]').click();
		check(dialog.open && !sent.length, 'The second press of a double click is no answer');
		// One that began then is none either, whenever it is let go; nor a key that is held.
		const run = dialog.querySelector('[data-question="run"]');
		run.dispatchEvent(new PointerEvent('pointerdown', {bubbles : true}));
		await read();
		run.click();
		check(dialog.open && !sent.length, 'Nor is one that began then');
		for (const key of ['Enter', ' ']) {
			const held = new KeyboardEvent('keydown', {key, repeat : true, bubbles : true, cancelable : true});
			check(!run.dispatchEvent(held), 'A held key presses nothing: ' + key);
			run.click();
			check(dialog.open && !sent.length, 'And what it pressed is no answer: ' + key);
		}
		await answer('cancel');
		check(!dialog.open && !sent.length, 'Cancel sends nothing');
		press('execute');
		await answer('run');
		check(!dialog.open && sent.join() === 'execute', 'Run sends it once');
		press('execute');
		check(dialog.open && sent.length === 1, 'It is asked each time');
		dialog.close();
		await new Promise(resolve => setTimeout(resolve));
		check(sent.length === 1, 'Closed in another way, as by Esc, nothing is sent');

		publish({selected : endpoints[1]});
		press('execute');
		is('Run pump / Trip?', 'The device wants this confirmed first.', 'Without a sentence, and two of one name');
		publish({selected : endpoints[2]});
		gone('another one was picked while it was asked about.', 'Another endpoint takes the question along');
		press('execute');
		is('Run fan / Trip?', 'The fan stops. <img src=x>', 'The sentence is text and turns nothing round');
		check(!dialog.querySelector('img'), 'It makes no elements');
		publish({actions : Object.freeze({...may, execute : false})});
		gone('something else is on its way to the device.', 'What cannot be sent any more is not asked about');
		publish({actions : Object.freeze(may)});
		press('execute');
		check(said() === '', 'A new question has nothing to say of the last one');
		publish({session : 8});
		gone('the connection was lost while it was asked about.', 'Another device takes the question along');
		press('execute');
		publish({writesEnabled : false, actions : Object.freeze({...may, execute : false})});
		gone('changes were turned off while it was asked about.', 'Locked meanwhile');
		publish({writesEnabled : true, actions : Object.freeze(may)});
		press('execute');
		publish({requestRevision : 2});
		gone('its values changed while it was asked about.', 'Other values are another request');
		press('execute');
		publish({requestRevision : 2});
		check(dialog.open, 'What changes elsewhere is nothing to it');
		await answer('cancel');
		publish({requestRevision : undefined});
		press('execute');
		publish({});
		gone('its values changed while it was asked about.', 'Of a provider that does not count them every change is one');
		publish({requestRevision : 2});
		press('execute');
		publish({current : false, session : 0, selected : null, actions : Object.freeze({...may, execute : false})});
		gone('the connection was lost while it was asked about.', 'The device has gone');
		publish({current : true, session : 8, actions : Object.freeze(may)});
		check(sent.length === 1, 'None of them was sent');
		publish({selected : Object.freeze({...endpoints[0], presentation : Object.freeze({label : 'Factory reset'})})});
		press('execute');
		is('Run Factory reset?', 'All settings go back to the factory\'s.', 'By the name that the view shows');
		publish({selected : endpoints[4]});
		press('call');
		is('Run SelfTest?', 'Ten seconds without readings.', 'A Service');
		await answer('run');
		check(sent.join() === 'execute,call', 'The Service is called');
		publish({selected : endpoints[3]});
		press('execute');
		check(!dialog.open && sent.join() === 'execute,call,execute', 'One that does not ask goes at once');

		publish({batch : batchOf([ endpoints[3], endpoints[0], endpoints[1], endpoints[0] ])});
		press('executeBatch');
		is('Run the Batch?', 'The device wants these confirmed first:\npump / Reset: All settings go back to the factory\'s.\npump / Trip',
		   'A Batch, each once');
		check(sent.length === 3, 'And it has not begun');
		await answer('run');
		check(sent[3] === 'batch' && sent.length === 4, 'One question for all of it');
		publish({batch : batchOf([ endpoints[1] ])});
		press('executeBatch');
		is('Run the Batch?', 'pump / Trip: the device wants this confirmed first.', 'The only one that asks');
		publish({batch : batchOf([ endpoints[1], endpoints[0] ])});
		gone('the Batch changed while it was asked about.', 'Another Batch takes the question along');
		// What the words do not have: one that stands there twice, one that asks nothing, the values of one, their order.
		const was = [ endpoints[1], endpoints[3], endpoints[0] ];
		for (const [other, message] of [
				 [ [...was, endpoints[1] ], 'One of them twice' ], [ [...was, endpoints[3] ], 'One more that does not ask' ],
				 [ [ endpoints[3], endpoints[1], endpoints[0] ], 'Another order' ]]) {
			publish({batch : batchOf(was)});
			press('executeBatch');
			check(dialog.open, message + ', asked');
			publish({batch : batchOf(other)});
			gone('the Batch changed while it was asked about.', message);
		}
		publish({batch : batchOf(was)});
		press('executeBatch');
		publish({batch : batchOf(was)});
		check(dialog.open, 'The same Batch is the same question');
		publish({batch : Object.freeze({...batchOf(was), items : Object.freeze(batchOf(was).items.map((item, at) => Object.freeze({...item, requestRevision : at === 1 ? 5 : 1})))})});
		gone('the Batch changed while it was asked about.', 'A value of one of them');
		publish({batch : batchOf(Array.from({length : 7}, (_, index) => endpoint(2, 10 + index, 'valve', 'V' + index, '')))});
		press('executeBatch');
		is('Run the Batch?', 'The device wants these confirmed first:\nvalve / V0\nvalve / V1\nvalve / V2\nvalve / V3\nvalve / V4\nand 2 more',
		   'The first five of many');
		const body = dialog.querySelector('.tux-question-text');
		const scrolled = body.scrollHeight > body.clientHeight;
		check(run.getBoundingClientRect().bottom <= dialog.getBoundingClientRect().bottom && dialog.getBoundingClientRect().bottom <= innerHeight,
		      'The buttons stay in the window');
		await answer('cancel');
		publish({batch : batchOf([ endpoints[3] ])});
		press('executeBatch');
		check(!dialog.open && sent.length === 5, 'A Batch that does not ask goes at once');
		press('execute');
		publish({selected : endpoints[0]});
		press('execute');
		check(dialog.open, 'Asked once more');
		view.unmount();
		check(!dialog.isConnected && sent.length === 6, 'The view takes its question along');
		return {passed : true, checks, scrolled};
	} finally {
		view?.unmount();
		host.remove();
	}
}
