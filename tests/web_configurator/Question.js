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
		writesEnabled : true, revision : 1, hasValue : false, hasDraft : false, hasResponse : false, dirty : false, error : '',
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
		operation : row.category === 2 ? 'command' : 'service', status : 'Draft', ...(row.ask ? {ask : row.ask} : {})
	})))});
	const host = document.createElement('section');
	document.body.append(host);
	let view;
	try {
		view = mountConfigurator(host, {provider});
		const dialog = host.querySelector('[data-role="question"]');
		const words = () => dialog.open ? [ ...dialog.querySelectorAll('h3, p') ].map(each => each.textContent) : [];
		const press = action => host.querySelector('[data-action="' + action + '"]').click();
		const answer = button => dialog.querySelector('[data-question="' + button + '"]').click();
		const is = (title, text, message) => check(words()[0] === title && words()[1] === text, message + ': ' + JSON.stringify(words()));

		press('execute');
		is('Run Reset?', 'All settings go back to the factory\'s.', 'A Command, with the device\'s own sentence');
		check(document.activeElement === dialog.querySelector('[data-question="cancel"]') && !sent.length, 'Cancel has the keys, and nothing is sent');
		answer('cancel');
		check(!dialog.open && !sent.length, 'Cancel sends nothing');
		press('execute');
		answer('run');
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
		check(!dialog.open, 'Another endpoint takes the question along');
		press('execute');
		is('Run fan / Trip?', 'The fan stops. <img src=x>', 'The sentence is text and turns nothing round');
		check(!dialog.querySelector('img'), 'It makes no elements');
		publish({actions : Object.freeze({...may, execute : false})});
		check(!dialog.open, 'What cannot be sent any more is not asked about');
		publish({actions : Object.freeze(may)});
		press('execute');
		publish({session : 8});
		check(!dialog.open && sent.length === 1, 'Another device takes the question along');
		publish({selected : Object.freeze({...endpoints[0], presentation : Object.freeze({label : 'Factory reset'})})});
		press('execute');
		is('Run Factory reset?', 'All settings go back to the factory\'s.', 'By the name that the view shows');
		publish({selected : endpoints[4]});
		press('call');
		is('Run SelfTest?', 'Ten seconds without readings.', 'A Service');
		answer('run');
		check(sent.join() === 'execute,call', 'The Service is called');
		publish({selected : endpoints[3]});
		press('execute');
		check(!dialog.open && sent.join() === 'execute,call,execute', 'One that does not ask goes at once');

		publish({batch : batchOf([ endpoints[3], endpoints[0], endpoints[1], endpoints[0] ])});
		press('executeBatch');
		is('Run the Batch?', 'The device wants these confirmed first:\npump / Reset: All settings go back to the factory\'s.\npump / Trip',
		   'A Batch, each once');
		check(sent.length === 3, 'And it has not begun');
		answer('run');
		check(sent[3] === 'batch' && sent.length === 4, 'One question for all of it');
		publish({batch : batchOf([ endpoints[1] ])});
		press('executeBatch');
		is('Run the Batch?', 'pump / Trip: the device wants this confirmed first.', 'The only one that asks');
		publish({batch : batchOf([ endpoints[1], endpoints[0] ])});
		check(!dialog.open, 'Another Batch takes the question along');
		publish({batch : batchOf(Array.from({length : 7}, (_, index) => endpoint(2, 10 + index, 'valve', 'V' + index, '')))});
		press('executeBatch');
		is('Run the Batch?', 'The device wants these confirmed first:\nvalve / V0\nvalve / V1\nvalve / V2\nvalve / V3\nvalve / V4\nand 2 more',
		   'The first five of many');
		const body = dialog.querySelector('.tux-question-text'), run = dialog.querySelector('[data-question="run"]');
		const scrolled = body.scrollHeight > body.clientHeight;
		check(run.getBoundingClientRect().bottom <= dialog.getBoundingClientRect().bottom && dialog.getBoundingClientRect().bottom <= innerHeight,
		      'The buttons stay in the window');
		answer('cancel');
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
