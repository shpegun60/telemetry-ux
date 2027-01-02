# Web presentation provider

For a ready SDK connection, start with
[`mountConfigurator(element, {session})`](../doc/SessionProvider.md). It owns one
local presentation and follows Session lifecycle automatically. The Session is
a Dynamic one (`connectDynamic`); the view is Dynamic only. Independent
views share the Session's existing FIFO; unmounting does not close or cancel it.
Accepted peer mutations invalidate cached values and lock stale drafts until an
explicit cancel/restart. The same Session provider now exposes Watchlist and
Mixed Batch. `mountWatchlist(host, {session})` and `mountBatchEditor(host, {session})`
reuse the existing editors and Session FIFO. TRM1/TBM1 records follow each new
admission; the reference profile requires separate `enableReadMany` and
`enableBatch` opt-ins. Individual FieldRead remains an explicit selection.

The advanced APIs below remain available for a host-owned low-level client.
`Provider.js` adapts one host-owned Telemetry SDK client to the reusable web
Configurator. It owns presentation values and editable drafts. The supplied SDK
client owns submission, its single FIFO, payload encoding, timeouts and recovery.
The provider does not open a connection, drive `process()`, retry an operation,
start its own polling timer, or close the client. Optional Watchlist polling is
driven by the mounted Session view's timer after Start, or explicitly by the
application's `tickWatch(now)` calls for advanced providers, as described below.

Use `createDynamicProvider({client})` with an already admitted SDK DynamicClient.
It exposes the `PresentationProvider` contract in [Provider.d.ts](Provider.d.ts)
and constructs no other client. There is no Static provider: the SDK's Static
JavaScript and TypeScript clients serve host code, not this view.

Subscribe after creating the provider, then render `provider.snapshot()` once.
`subscribe(listener)` returns an unsubscribe function and subsequently delivers
immutable state. Exceptions from one subscriber do not suppress other
subscribers. A subscriber may invalidate the provider; other synchronous state
mutations from a subscriber are refused to keep publication bounded.

Select an endpoint key from `snapshot().endpoints`. `refresh()` reads a Field.
After a successful read, `beginEdit()` creates a private draft. Command and
Service selection prepares canonical zero arguments, including the distinct
Void and empty-structure cases. These zero arguments are initial editor values,
not device defaults. Writes, Command and Service submission require the host to
opt in with `setWritesEnabled(true)`; this UI setting is not an authorization
mechanism on the device.
This opt-in belongs to the current admission. Invalidation or a changed
schema/session clears it; the host must ask again after `sync()` admits the new
identity. Enabling mutations while the provider is not current is refused.
Ordinary same-session `sync()` calls preserve the setting. Historical operation
outcomes remain visible independently of this permission.

`rows(path, {source, offset, limit})` returns direct children of a structure or
array, or one scalar row. The maximum window is 128 rows. An expanded nested row
is read using its returned path. Sources are `value`, `draft` and `response`.
There is no DTO, mutable array, payload or callback in public state. Enum codes
and U64/S64 values remain exact decimal text; open enum values are accepted by
the existing SDK codec. Boolean input is `true` or `false`; integers use decimal
text without a JavaScript Number intermediate for U64/S64. Signed zero is shown
as `-0`. JavaScript numeric values do not preserve arbitrary NaN payload bits.
For Field editing, the provider privately owns the checked original payload and
passes it to the SDK's preserving write operation. The SDK retains original wire
bytes for unchanged leaves, including signed signaling NaNs, while explicitly
changed values use the existing canonical encoder. The provider does not encode
or patch floating-point bytes itself.
A NaN-to-NaN edit retains the seed representation; numeric text does not select
NaN payload bits.

A firmware may want a person asked before a Command or a Service runs (`.ask("...")`). Such an endpoint, and an item of the Batch with one, has `ask: { text }`, its text
empty where the device has no sentence for it. The mounted views ask before they send it, by *Execute*, *Call* and *Execute Batch*: one dialog, its *Cancel* with the keys, and for
a Batch one question for all of it, the first five by name. In its first half second it takes no press, which may be the second one of a double click. After *Run* exactly
what was asked about goes, or nothing: with other values, another Batch, another device, another endpoint picked or changes locked the question goes, and the view says "Not run: the Batch changed while it was asked about." A provider of your
own says with `requestRevision`, in its state and in the items of its Batch, when the values are others; without it every `revision` counts as that. `execute()`, `call()` and `executeBatch()` of a provider ask nobody: a host with buttons of its own asks itself. It guards against
a slip of the hand and is no lock. This may still change.

Forward each raw input string with its row path and the revision captured when
that live row was rendered to `setText(path, text, revision)`. Retire old editors
when the selection or session changes; never attach the latest global revision
to an input from an earlier row. Invalid or intermediate text remains visible;
the previous canonical draft is retained and Apply/Execute/Call are disabled
until the errors are resolved. Canonical validation uses the existing generated
codec or SDK `encodeValue`, not a second payload codec. A stale revision refuses
the edit. Actions return a synchronous boolean indicating whether they started;
completion arrives through state subscription. A submission with request ID zero
retains the preceding snapshot and draft.
The original Field payload stays with its draft even if a later Refresh obtains
a newer value. This is the draft's known base, not a server-side compare-and-swap
or a guarantee against concurrent device changes. Cancel, accepted Write,
selection changes and invalidation retire the corresponding private seed.

Accepted Write retires the old Field value and draft. A confirmed Write is
followed by a separate FieldRead. The `write` and `readback` outcomes remain
separate, including a confirmed Write followed by a failed readback. Service
responses are privately copied before publication. Command `Accepted` remains
distinct from `Executed`; neither `OutcomeUnknown` nor any other failure causes
automatic replay.

Each outcome retains its raw SDK status, dispatch and endpoint status. `name` is
the SDK client status name, while `display` describes the application or routing
outcome. For example, a checked Service refusal can have `name: 'Ok'` and
`display: 'InvalidArgument'`; it still has `succeeded: false`.

The host must call `provider.invalidate()` **before** revoking, resetting or
closing the SDK client, and `provider.sync()` after a new admission. Invalidation
retires values and drafts immediately. Calling `sync()` cannot make that same
explicitly revoked session current again. Completion still preserves known
operation facts, with `Stale` value interpretation and historical session labels;
it cannot publish values into a different session. Calling `sync()` also detects
an already revoked client, but host notification is required for immediate DOM
notification because the SDK does not expose a presentation subscription.

Presentation traversal has explicit configurable `limits`: by default 65,536
expanded nodes, depth 64 and 1,048,576 wire bytes for one selected value. Type
preflight happens before value initialization or copying, including zero-byte
arrays. Exceeding a limit reports an editor error instead of allocating the DTO.
Rows remain lazy even though the SDK and provider own a complete selected value.

Unmounting the renderer only removes presentation subscriptions and DOM. The
host retains responsibility for every client, transport and pending operation.

## Browser WebSocket carrier

The implementation belongs to the headless SDK. The existing
`telemetry-ux/transports/websocket` path re-exports
`telemetry-sdk/transports/websocket/carrier`; use the matching SDK/UX package pair.
That borrowed-only entry point does not load the optional connection coordinator.
Browser hosts using an import map must map the SDK carrier subpath as shown in the
[reference demo](../examples/web_demo/index.html). The assets exporter includes
that same bounded module graph automatically.

Use one already-open, exclusively borrowed browser socket for complete binary
Encoded messages. Bootstrap and admission belong to the application:

```js
import {DynamicClient} from 'telemetry-sdk/dynamic';
import {bindWebSocket} from 'telemetry-ux/transports/websocket';

const port = bindWebSocket(openSocket, {
    onDisconnect() {
        provider.invalidate();
        client.close();
        provider.sync();
        openSocket.close();
    }
});
const client = new DynamicClient({backend: port.backend});
// Admit the independently checked schema/header and session, then create provider.
```

The callback runs once after the carrier has ended and detached its listeners;
the host must ensure that its client/provider exist before processing socket
events. `port.dispose()` ends the binding and invokes that same callback. It
does not close the borrowed socket. A socket has one carrier binding for its
entire lifetime, including after disposal. Reconnect creates a fresh socket,
client and presentation owner after the application's recovery requirements.
Unmounting the Configurator does not dispose the carrier.

The carrier creates one ordinary SDK `EncodedBackend`, with no additional
request queue, timer, correlation map, retry or automatic reconnect. Only
complete binary messages of 32..65,536 bytes are accepted. The optional
`maxFrameBytes` limits both directions; `maxBufferedBytes` bounds the browser's
queued sends and defaults to twice that frame limit. A malformed carrier message,
socket error or close notifies the host; the SDK validates actual TEQ1 correlation
and payload semantics. It remains responsible for operation deadlines.

`WebSocket.send()` copies request bytes, but returning does not acknowledge
remote execution. A send error or buffer refusal after the SDK authorized a
mutation can conservatively produce `OutcomeUnknown`, even when the browser
sent no frame. Logical disposal and a local socket close are not proof that a
remote operation stopped. Keep known results and complete the required recovery
before admitting another device session. No exactly-once guarantee is added.

`encodedOptions: {readMany: true, batch: true}` only opts into local backend
support. The application must independently verify matching remote capabilities.
The localhost [WebSocket demo](../examples/web_demo/README.md) obtains independently
admitted, session-bound TRM1/TBM1 records through its application-owned bootstrap
routes and exercises both operations against a native Model. This is host
integration coverage, not qualification of a firmware HTTP/WebSocket server.
The adapter supports native browser WebSocket methods; it is not a generalized
EventTarget transport. See the [installed consumer gate](../tests/websocket_transport/README.md)
for the separate carrier, host-lease and real browser/native checks.

## Declarative HTML element

With the host's normal npm/import-map resolution and the existing
`Configurator.css` loaded, use the same provider with a custom element:

```html
<telemetry-configurator id="device-settings"></telemetry-configurator>
```

```js
import {defineConfiguratorElement} from 'telemetry-ux/web';

defineConfiguratorElement();
document.querySelector('telemetry-configurator').provider = provider;
```

`provider` is the host's already-created Dynamic presentation provider.
It is a JavaScript property, not an HTML attribute or a connection URL. The
default tag has TypeScript DOM typing. A custom name can use the returned
constructor: `const Settings = defineConfiguratorElement('device-settings')`.
Registration is explicit; importing the package works in Node without DOM
globals. Calling registration requires a browser DOM. Repeating a known
registration returns the same constructor; an existing foreign registration is
refused.

The element mounts the existing renderer only while connected and supplied with
a provider. Assigning a provider before connection or before registration is
supported. Reassigning the same provider does no work. An invalid provider shape
throws before replacing the preceding view; assigning `null` removes that view.
Removing the element unsubscribes its presentation, retains its provider, and
reconnecting mounts one fresh view. Application-owned light-DOM children remain
intact, so host panels and the existing stylesheet keep working.

Normal assignment and connection mount synchronously. If a custom provider's
subscribe/unsubscribe callback removes the element or replaces its provider, a
retired candidate is cleaned up and the latest presentation is reconciled in a
coalesced microtask follow-up. At most one follow-up is pending; there is no polling timer
or SDK operation queue. The element never invokes host close, invalidate,
cancel, transport or operation methods as part of its lifecycle. The host keeps
responsibility for client admission, processing, pending work and recovery, just
as with `mountConfigurator`.

## Independent editors and panels

Use the same provider in a full Configurator or mount only the selected endpoint
inside an existing application layout:

```js
import {mountFieldEditor, mountCommandPanel, mountServicePanel} from 'telemetry-ux/web';

// The application selects an endpoint explicitly. Mounting never selects or sends.
provider.select(fieldKey);
const field = mountFieldEditor(document.querySelector('#field'), {provider});
const command = mountCommandPanel(document.querySelector('#command'), {provider});
const service = mountServicePanel(document.querySelector('#service'), {provider});
// Remove one view without closing the shared provider or client.
field.unmount();
```

These panels reuse the Configurator's exact editor, validation, lazy row traversal
and result display. They omit endpoint navigation and follow the host's current
selection. A category mismatch shows a selection prompt and disables operations;
it does not change the shared selection. Multiple mounted panels may share one
provider, one client and one FIFO. Selection, mutations and lifecycle stay with
the application and the provider's existing session-scoped permission policy.

The full Configurator also renders `state.watch` when the provider exposes the
optional Watchlist contract. Use `mountWatchlist(host, {provider})` for a separate
read-only table. Add the host-selected Field, choose ReadMany or the explicit
Individual fallback, then Refresh once or Start polling. The table keeps exact
integer text and per-item statuses; an accepted cycle locks edits until it is
finished, including after Stop. Mounting performs no request. A `{session}` mount
automatically polls after Start; an advanced `{provider}` mount leaves polling
with the application's `provider.tickWatch(now)` loop by default. The optional
`autoPoll` boolean overrides that default. Stop, unmount and session revocation
remove the view's timer. Start uses `performance.now()` by default. Applications with a different clock
pass the same clock as `now: () => ownerTimeMs` to the mount function. Capability
admission remains a host decision, not an automatic fallback inferred by the UI.

The built-in Dynamic providers implement this optional contract for
distinct readable scalar/enum Fields (wire values at most eight bytes), without
an artificial 32-row host limit. ReadMany splits a full cycle into ordered chunks
that respect the remote item/request/reply budgets, with at most 32 Fields in a
single wire operation. Each result is published for its completed chunk; the full
list is not an atomic snapshot. One pending request prevents backlog. Integer
intervals from 1 to 60,000 ms are nominal; a busy cycle skips missed ticks and the
device, transport and event loop determine achievable throughput.
Long lists scroll inside a keyboard-focusable pane with fixed column headings,
so Start/Stop remain outside the values scroller. Set `--tux-watch-height` on the
host to override its default viewport-relative height.
The application enables the SDK backend's `readMany: true` option and supplies
the remote TRM1 bytes for the admitted session:

```js
// The host already owns its admitted client and capability discovery.
provider.setReadManyCapability(capabilityBytes);
provider.addWatch(fieldKey);
provider.refreshWatch(); // One cycle of ordered bounded ReadMany requests.
// For periodic reads, call startWatch with the same monotonic clock as tickWatch.
provider.startWatch(performance.now());
// In the application's existing owner loop:
provider.tickWatch(performance.now());
provider.stopWatch();
```

The capability is copied and the SDK checks it before transmission. Each new
admission clears it and the watch selection. Invalidated callbacks publish no
values. There is one accepted read at a time; missed polling ticks are skipped.
Stop drains an accepted read before list/mode changes are allowed. Individual
mode must be selected explicitly with `setWatchIndividual(true)`; endpoint
refusals retain per-item statuses and the cycle continues, while transport or
session failure stops it. Accepted mutations mark previous watch readings Stale.

Legacy custom providers remain compatible with `PresentationProvider` and may
omit Watchlist entirely. The factories return `WatchPresentationProvider`; its
extended state/actions are also available through exported TypeScript types.

## Shadow slots and styling

The default custom element retains its existing light-DOM behavior. Register a
different tag with an explicit option for encapsulated styling and named slots:

```js
defineConfiguratorElement('device-control', {shadow: true});
document.querySelector('device-control').provider = provider;
```

```html
<device-control>
  <h2 slot="header">Power analyzer</h2>
  <p slot="before-content">Application instructions</p>
  <aside slot="after-content">Application diagnostics</aside>
  <small slot="footer">Connected by the host application</small>
</device-control>
<style>
  device-control::part(header) { border-bottom: 1px solid steelblue; }
  device-control::part(request) { background: #172735; }
</style>
```

Shadow mode loads `Configurator.css` from the installed package beside the module;
serve that local asset with the other UX files. Public parts are `root`, `header`,
`permission`, `endpoints`, `actions`, `value`, `request`, `response`, `outcomes`,
`status`, `error`, `watchlist` and `watch-value`. Slot content remains application-owned across provider
replacement and detach/reconnect. The registration option is fixed for a tag;
re-registering it with different options throws. The same underlying renderer
and lifecycle contract apply in both modes.

## Mixed Batch editor

Providers with the optional Batch contract expose one ordered, editable plan in
the full Configurator. Mount `mountBatchEditor(host, {provider})` to embed just
that plan in an existing application. The host selects endpoints; Add appends a
FieldRead, FieldWrite, Command or Service, while View / edit selects one item's
arguments or response. Up, Down and Remove edit the plan locally. The editor
uses the same lazy scalar/enum/structure/array renderer as individual operations.

FieldWrite arguments are a **new full replacement DTO**, initialized to canonical
zero values. They are not a read-modify-write copy and are not device defaults.
Review every member before executing. FieldRead has no argument DTO. The host
must supply the independently discovered Batch capability for the current
session; the UI never substitutes individual operation calls.

Execute Batch performs one explicit provider submission. Mutating plans require
the session's write permission; all plan edits remain locked until the accepted
request completes or drains. Results stay in input order and retain distinctions
such as `Accepted`, `NotExecuted`, failure and `OutcomeUnknown`. A selected
successful response is shown through the same DTO viewer. The editor adds no
automatic replay, readback, atomicity or exactly-once guarantee. Reconnect and
recovery remain the host's responsibility, as for individual mutations.

Additional shadow parts are `batch`, `batch-request`, `batch-response` and
`batch-result`. Mounting or removing a Batch view creates no client, execution
queue, transport or operation. It only subscribes to the host-owned provider.
