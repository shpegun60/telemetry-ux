// One Session owns connection and execution. The Configurator owns presentation. MIT.
import {connectDynamic, demoWebSocket} from 'telemetry-sdk';
import {mountConfigurator} from 'telemetry-ux/web';

const element = id => document.getElementById(id);
// This starter implements the reference-server contract documented in README.md.
const transport = demoWebSocket(location.origin, {enableReadMany : true, enableBatch : true});
let session, view, unsubscribe, working = false;

function render()
{
	const exists = session && session.state !== 'closed';
	element('connect').disabled = working || exists;
	element('disconnect').disabled = working || !session?.ready;
	element('reconnect').disabled = working || !exists || session.ready;
	element('close').disabled = working || !exists;
	element('status').textContent = working ? 'Working…' : session?.state ?? 'Not connected';
}

async function run(action)
{
	if (working)
		return;
	working = true;
	element('error').textContent = '';
	render();
	try {
		await action();
	} catch (error) {
		element('error').textContent = `${error.code ?? error.name}: ${error.message}`;
	} finally {
		working = false;
		render();
	}
}

element('connect').onclick = () => run(async () => {
	view?.unmount();
	unsubscribe?.();
	session = await connectDynamic({transport});
	unsubscribe = session.subscribe(render);
	try {
		view = mountConfigurator(element('device'), {session});
		element('empty').hidden = true;
	} catch (error) {
		await session.close();
		throw error;
	}
});
element('disconnect').onclick = () => run(() => session.disconnect());
element('reconnect').onclick = () => run(() => session.reconnect());
element('close').onclick = () => run(() => session.close());

// Host-owned teardown; removing a view alone must not close a shared connection.
export async function dispose()
{
	view?.unmount();
	unsubscribe?.();
	await session?.close();
}

render();
