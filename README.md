# Telemetry UX

Telemetry UX contains reusable presentation libraries and examples for
[Telemetry SDK](https://github.com/shpegun60/telemetry-sdk). The GUI is Dynamic
only: it discovers a device from its Descriptor. The Static C++, JavaScript and
TypeScript clients stay in the SDK for hand-written and generated host code. Protocols, codecs,
clients and portable transport components remain in the SDK. The UX applications reuse
one existing client/FIFO per session. Complete application examples live under
`examples/`; the root CMake project builds the reusable
Qt view by default; applications and SDK-backed providers are explicit options.

## Version and the API

This is version `1.11.1`, paired with Telemetry SDK `1.4.0` (the revision in
`.github/release-pair.json`). The API is frozen: `1.0.x` fixes without breaking it, `1.1.0`
adds compatible features, `2.0.0` is for an incompatible change. The frozen surface is listed in
[`api/listing.txt`](api/listing.txt) and held by `tools/api_listing/check.py` in CI; what it covers
and does not is in [MIGRATION.md](MIGRATION.md#100-the-api-frozen-december-2026). What is so new that
nobody has worked with it says in its comment that it
[may still change](MIGRATION.md#what-may-still-change).

## Licences

UX is under the MIT licence, and so is the SDK. The curves of the plots are drawn with Qt Canvas Painter, a module of Qt that is
under the GPL, version 3, or comes with a bought Qt, and every program built on UX's panels carries it. Inside one's own
firm such a program may be used as it is; given to others, its source is open under the GPL, or Qt is bought, or UX is
built without the module: `-DTELEMETRY_UX_BUILD_CANVAS_PAINTER=OFF`, and the processor draws the curves.
[More of it, and what it costs](doc/YourDeviceIn15Minutes.md#given-to-others). The other modules of Qt that UX uses are
under the LGPL too: [Qt Licensing](https://doc.qt.io/qt-6/licensing.html).

## Universal Inspector

The [Inspector](examples/inspector/README.md) discovers an unknown device, reads
Fields, edits configuration, executes Commands, calls Services and polls a
scalar Watchlist. Its existing Demo and loopback TCP modes work without a board.
The UART mode uses the SDK's optional SerialPort transport.

Install a matching Qt kit and SDK prefix, then configure, build and launch:

```sh
cmake -S examples/inspector -B /external/inspector -G Ninja \
  -DCMAKE_PREFIX_PATH="/path/to/sdk-prefix;/path/to/qt-prefix"
cmake --build /external/inspector --parallel 2
/external/inspector/telemetry-inspector-qml
```

For UART, add `-DINSPECTOR_ENABLE_SERIAL=ON` and use an SDK prefix that contains
`qt_serial_transport`. The application build needs no COBS checkout, SDK source
tree, generated per-device DTO or Python installation. The application README
lists the SDK components to install. To include the same application from the
root CMake project, set `-DTELEMETRY_UX_BUILD_INSPECTOR=ON`. The default library
build leaves the application disabled and does not discover the SDK.

## Embed the Configurator in your application

The [typed-value and tree-table guide](doc/TypedValues.md) describes the
shared Device-tree/Details columns, bool/enum editors, exact float input and
categorical (boolean and enum) curves on the live Plot.

New here? [Your device in 15 minutes](doc/YourDeviceIn15Minutes.md): a program of your own for
your device, from nothing to a window that connects, shows, changes and draws its values. It begins with one archive from the
[page of the releases](https://github.com/shpegun60/telemetry-ux/releases): a double click on `Install.bat` in it, or `sh install.sh`, builds the
libraries and puts them where they stay.
[A device's program in QML](doc/QmlElements.md) has every element it can declare:
values, Commands, plots, arrays, recording.

To start from another complete application instead of assembling examples, use the
[project creator](doc/ProjectStarter.md):

```sh
python -B tools/create_project.py --target dynamic-qml --name MyDevice --output /projects/MyDevice
```

It creates an application-owned Qt Creator project with a small Model and two
independent panels. Use `--target web-device` for the complete HTTP/WebSocket
browser starter. Existing directories are never overwritten.

For an existing device with the documented TCP reference profile, create the
[connected Qt project](doc/ProjectStarter.md#qt-creator-connect-to-a-device):

```sh
python -B tools/create_project.py --target qt-connection --name MyDevice --output /projects/MyConnectedDevice
```

Open its `CMakeLists.txt` in Qt Creator with matching installed SDK/UX prefixes.
Both panels have endpoint navigation; the SDK Session owns discovery and progress.

Use the same [Configurator view](lib/qml/README.md) inside your own Qt Quick
window or tab. Install the view package, link `TelemetryUX::configurator` and
supply a QObject provider:

```qml
import Telemetry.UX

Configurator {
    anchors.fill: parent
    provider: host.deviceProvider
}
```

A program that draws its own samples, with no SDK, needs three steps beyond the link: call
`telemetry::ux::registerQmlTypes()` before loading QML (the module is a static library and a
linker drops its registration otherwise; `TracePlot` and the panels' C++ types need it),
select the style (`QQuickStyle::setStyle("TelemetryDark")`, fallback `Basic`) and link it:

```cmake
find_package(TelemetryUX 1.0.0 CONFIG REQUIRED COMPONENTS configurator style)
target_link_libraries(app PRIVATE TelemetryUX::configurator TelemetryUX::style)
```

[The Plot over a program's own samples](lib/qml/Telemetry/UX/README.md#the-plot-and-the-batch-ux-4e)
is that program, checked by `tests/qml_package` (`OwnPlot`).

The [provider contract](lib/qml/Telemetry/UX/README.md) keeps connection controls,
permission opt-in and device ownership in the host. The view creates no client,
transport or FIFO; device progress remains host-owned. Use the installed
[Dynamic QML provider](doc/DynamicConfigurator.md) for independent panels over an
existing native Workbench owner. The Inspector uses those same installed models
and can create independent providers through `createConfigurator()`.

The pure Qt module can be built and installed without any Telemetry SDK:

```sh
cmake -S . -B /external/ux-library -G Ninja \
  -DCMAKE_PREFIX_PATH=/path/to/qt-prefix \
  -DCMAKE_INSTALL_PREFIX=/path/to/ux-prefix
cmake --build /external/ux-library --parallel 2
cmake --install /external/ux-library
```

[The library by its layers](doc/Layers.md) has every component, the option that builds
it and what it links. Enable `TELEMETRY_UX_BUILD_QT_CONNECTION` for the SDK-owned
connection binding and the QML elements, `TELEMETRY_UX_BUILD_DYNAMIC_CONFIGURATOR` for a
provider over an existing Workbench, or `TELEMETRY_UX_BUILD_READING` alone for a program
that reads a device without QML. These optional components accept installed SDK targets or targets
already supplied by a parent CMake project through `add_subdirectory`.

An installed consumer needs neither the UX source tree nor a QML plugin or manual
engine import path. The [package test](tests/qml_package/README.md) verifies that
path after moving the install prefix and hiding the producer source/build tree.

Optional [presentation metadata](doc/PresentationMetadata.md) adds labels, units,
plain-text help and advisory range/step hints to Web and Qt editors using the
same JSON document. It is matched to a schema fingerprint; it does not change
wire values, permissions, validation or connection ownership.

The Session-backed Dynamic Qt provider also supports
[device-tree previews and typed Details](doc/EndpointPreviews.md). Selecting a
Field shows its type, access, size and expandable local definition before Read.
Selection and definition expansion send no request; Refresh reads the Field.
The tree's **Preview values** control starts off; turned
on for a supported provider, it requests Fields visible under expanded branches at
low priority. An
aggregate's payload is requested only when expanded, then its children share
one owned Field payload. Commands and Services are metadata only in this tree.

The shared Dynamic Field/Command/Service editor offers Boolean choices and enum
choices labelled with both name and exact numeric code. Unknown enum codes stay
manually editable. F32/F64 editors keep entered text separate from the prepared
typed `canonicalText`, displayed as **Encoded**, without converting U64/S64 or
enum codes through a QML Number. Preview requests are spaced by at least 500 ms,
with a 5-second refresh age, one pending request, at most 64 cached Fields,
256 KiB cached payload and 8 KiB per Field. The linked contract gives the
remaining demand, expansion and lifecycle bounds.

## Browser Configurator

Start with the [own-device application](examples/web_device_starter/README.md) to
change one small Model and run a complete connection, editing and recovery flow.
It uses the installed SDK dispatcher, shared reference HTTP/WebSocket server and
the same Configurator below. It needs no generator.

The [browser view and providers](web/README.md) offer the same Field, Command and
Service workflow over a Dynamic connection.
Install matching local `telemetry-sdk` and `telemetry-ux` npm tarballs, then pass
the SDK Session directly to the view:

```js
import {connectDynamic, demoWebSocket} from 'telemetry-sdk';
import {mountConfigurator} from 'telemetry-ux/web';

const session = await connectDynamic({transport: demoWebSocket(location.origin)});
const view = mountConfigurator(document.querySelector('#device'), {session});
// When the host is done: view.unmount(); await session.close();
```

The [Session adapter](doc/SessionProvider.md) follows lifecycle automatically.
Multiple views borrow one Session/FIFO and own separate selection and drafts;
unmounting a view leaves connection ownership with the host. Fields, Commands,
Services, Watchlist and Mixed Batch use that same Session. TRM1/TBM1 and backend
support are checked independently, with explicit Individual FieldRead fallback.
The [two-view example](examples/session_web/README.md) runs with
the existing reference server. `demoWebSocket` describes that server's bootstrap;
it is not a generic production server profile.

For advanced hosts that already own an admitted low-level client:

```js
import {createDynamicProvider, mountConfigurator} from 'telemetry-ux/web';

const provider = createDynamicProvider({client});
const view = mountConfigurator(document.querySelector('#device'), {provider});
```

The renderer builds request forms from the schema, keeps 64-bit inputs as decimal text, preserves invalid/intermediate input
and reads back the device's applied configuration. Changes require explicit
opt-in; `Accepted`, `Executed`, endpoint refusal and `OutcomeUnknown` stay distinct.
Editing a Field keeps its original wire payload privately so unchanged F32/F64
NaNs retain their sign, signaling bit and payload when another member is edited.

The host forwards lifecycle changes with `provider.invalidate()` before closing
or resetting its client, and `provider.sync()` after a new admission. Removing a
view with `view.unmount()` keeps client ownership with the host. Applications can
load `telemetry-ux/configurator.css` and resolve package imports through their
existing bundler or import map. These packages are development artifacts; no
registry publication is implied.

The [local browser demo](examples/web_demo/README.md) uses a persistent native
Model and the existing Encoded dispatcher. Its [installed consumer test](tests/web_configurator/README.md)
checks the Dynamic client in Chromium: Fields, Commands, Services, bounded
scalar Watchlists and explicit mixed Batch editing through the same SDK FIFO. The host supplies discovered TRM1/TBM1 capability bytes for each
session; Individual FieldRead remains an explicit Watchlist mode.

For device-hosted files, the [deploy exporter](tools/README.md) turns a prepared
application and its installed runtime packages into a relocatable `vendor/`
bundle with MIME/length/SHA-256 manifest and an optional C++17 Flash asset table.
In a created own-device project, `python -B prepare.py --export-web cpp` prepares
that bundle in one step; `python -B serve.py --exported` tests it locally. Follow
the [own-device deploy guide](doc/OwnDeviceDeploy.md) for file budgets and extra assets.
The target needs no Node or Python. Its HTTP/WebSocket stack and admission policy
remain application-owned; exporting files does not supply an STM32 Ethernet port.

The [presentation/deploy acceptance snapshot](https://github.com/shpegun60/telemetry-ux/tree/v1.0.0/doc/evidence/presentation-deploy-2026-11-08)
of the 1.0.0 release publishes exact revisions, CI links and the limits of the
retained evidence.

For an existing browser WebSocket connection, the optional
[`telemetry-ux/transports/websocket` carrier](web/README.md#browser-websocket-carrier)
binds the SDK's ordinary Encoded backend. The host retains bootstrap, session,
client and socket ownership. The same demo can use a persistent localhost
WebSocket; this is a host integration example, without a firmware network server.

For low-level file inspection, the [structured payload tools](examples/structured_client/README.md)
open Descriptor, ValuesFile and response bytes and save Service request payloads.
They use the installed SDK codec and a separate localhost demonstration. The
standard Configurator remains the normal interface for connected-device work.

For declarative HTML embedding, register the standard element and attach the
same host-owned provider:

```html
<telemetry-configurator id="device"></telemetry-configurator>
<script type="module">
  import {defineConfiguratorElement} from 'telemetry-ux/web';
  defineConfiguratorElement();
  document.querySelector('#device').provider = provider;
</script>
```

The host supplies its Dynamic `provider`. It can assign
it before or after connecting the element. Detaching the element removes only
its presentation subscription; reconnecting displays the provider's current
state. The host retains connection and client ownership. See the
[element contract](web/README.md) for replacement and lifecycle behavior.

## Paths

Every panel names an endpoint and the values inside it one way, as device code
does: groups and the endpoint joined by `/`, then `.member` and `[i]`
(`adc/channel1/Gain`, `adc/Config.rateHz`, `data/Samples[3]`). A key of the
older dotted grammar (`device.Config.Gain`) names nothing; nothing converts it.
The UX reads descriptor v3.1 only, as the SDK does. [History](doc/History.md)
says what a host that used the Static GUI, the generator package or old keys
changed. [Source provenance](doc/History.md#generator-source-provenance)
records the SDK revisions from which the implementations were moved.
No registry publication or new hardware qualification is implied.

[SDK + UX source audit](https://github.com/shpegun60/telemetry-ux/tree/v1.0.0/doc/evidence/sdk-ux-audit-2026-11-05) records source coverage, confirmed repairs and qualification limits.
