// Public programmer journey; the existing demo owns all transport/model bytes. MIT.
import {connectDynamic, demoWebSocket} from 'telemetry-sdk';
import {
	createSessionProvider,
	mountConfigurator,
	mountFieldEditor,
	mountCommandPanel,
	mountServicePanel,
	mountWatchlist,
	mountBatchEditor
} from 'telemetry-ux/web';

const transport = demoWebSocket(location.origin, {enableReadMany : true, enableBatch : true});
const session = await connectDynamic({transport, timeoutMs : 5000});
const configId = session.schema.fields.find(row => row.name === 'Config').id;
const field = {
	category : 'field',
	catalog : 'control',
	name : 'Config'
};
const views = {
	full : mountConfigurator(document.querySelector('#full'), {session}),
	a : mountFieldEditor(document.querySelector('#field-a'), {session, endpoint : field}),
	b : mountFieldEditor(document.querySelector('#field-b'), {session, endpoint : field}),
	command : mountCommandPanel(
	    document.querySelector('#command'),
	    {session, endpoint : {category : 'command', catalog : 'control', name : 'Accepted'}}),
	service : mountServicePanel(
	    document.querySelector('#service'),
	    {session, endpoint : {category : 'service', catalog : 'control', name : 'Inspect'}}),
	watch : mountWatchlist(document.querySelector('#watch'), {session}),
	batch : mountBatchEditor(document.querySelector('#batch'), {session})
};
const borrowed = createSessionProvider({session, endpoint : field});
views.borrowed = mountFieldEditor(document.querySelector('#borrowed'), {provider : borrowed});
const invalidMounts = [];
for (const options of [{}, {session, provider : borrowed}]) {
	const host = document.createElement('div');
	try {
		mountConfigurator(host, options);
	} catch (error) {
		invalidMounts.push(error instanceof TypeError && host.childNodes.length === 0);
	}
}
const providers =
    Object.fromEntries(Object.entries(views).map(([ name, view ]) => [name, view.provider]));
session.subscribe(state => document.querySelector('#status').textContent = state.state);
document.querySelector('#disconnect').onclick = () => session.disconnect();
document.querySelector('#reconnect').onclick = () => session.reconnect();
window.suite = {
	session,
	views,
	providers,
	borrowed,
	invalidMounts,
	mode : 'dynamic',
	async seedNaN() {
	    const before = await session.read(configId);
	    before.value.f32 = NaN;
	    before.value.zero = -0;
	    const result = await session.write(configId, before.value);
	    providers.a.invalidateData('Host initialized NaN fixture');
	    return result.succeeded;
	},
	async hasNaN() {
	    const result = await session.read(configId);
	    return result.valueStatus === 'Ok' && Number.isNaN(result.value.f32) &&
	           Object.is(result.value.zero, -0);
	},
	snapshot(name) {
	    return JSON.parse(
	        JSON.stringify(providers[name].snapshot(),
	                       (_, value) => typeof value === 'bigint' ? value.toString() : value));
	},
	async close() {
	    for (const view of Object.values(views))
		    view.unmount();
	    borrowed.dispose();
	    await session.close();
	}
};
document.body.dataset.ready = 'true';
