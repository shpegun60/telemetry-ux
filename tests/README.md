# Tests

One directory per suite; [support/](support) holds the code several suites share. The last column
names the job of [ci.yml](../.github/workflows/ci.yml) that runs a suite.

Job names: **Qt** = "Installed pure Qt Configurator (Linux)", **Inspector** = "Installed SDK
Inspector (Linux)", **Web** = "Installed web Configurator (Linux)", **QML** = "Installed Dynamic
QML Configurator (Linux)", **15 minutes** = "Your device in 15 minutes, as the page says (Linux)".
A suite marked QML runs twice, in a part "…, g++, … (Linux)" and a part "…, sanitizers, … (Linux)" of that job; `packages`
and the API listing in the first only.

## Qt panels, models and QML elements

| Suite | What it covers | CI |
|---|---|---|
| [dynamic_qml_configurator](dynamic_qml_configurator/README.md) | the installed Dynamic QML providers | QML |
| [qt_connection](qt_connection/README.md) | the Session-backed Qt connection over installed packages | QML |
| [dynamic_watchlist](dynamic_watchlist/README.md) | the Watchlist scheduler and rows | QML, built and run by qt_connection |
| [dynamic_batch](dynamic_batch/README.md) | the Batch presentation | QML, built and run by qt_connection |
| [endpoint_previews](endpoint_previews/README.md) | endpoint metadata and lazy previews | QML, built and run by qt_connection |
| [qml_layout](qml_layout/README.md) | geometry and interaction of the panels | Inspector; also QML through qt_connection |
| [device_files](device_files/README.md) | the Device files models and panel | QML |
| [presentation_metadata](presentation_metadata/README.md) | the labels, units and hints document | QML |
| [qml_session](qml_session/README.md) | the connection made in QML | QML |
| [qml_types](qml_types/README.md) | a program for only one firmware: the refusal, what its window says, Save, the build after it, two devices | QML |
| [qml_program](qml_program/README.md) | the connection bar, what a device lacks, the first window, `telemetry_program()` | QML |
| [qml_log](qml_log/README.md) | the log and the problems of a program: the models, a session with a device, the panels | QML |
| [qml_files](qml_files/README.md) | the device's files of a session: no changed copy is lost in any order of events, the questions, downloads, the log; and its two panels in windows | QML |
| [qml_life](qml_life/README.md) | every element through a connection's whole life | QML |
| [qml_recording](qml_recording/README.md) | recording and history plots from QML | QML |
| [qml_serial](qml_serial/README.md) | a session over a serial port | Inspector |
| [recording](recording/README.md) | the recording store and reader | QML |
| [qt_device](qt_device/README.md) | the template of a program of one's own, over the training device; `made.py`: what the creator makes from a device's values | QML; `page.py` in 15 minutes |
| [plot_speed](plot_speed/README.md) | what the Plot costs, drawn by the graphics card and by the processor | by hand |
| [theme_contrast](theme_contrast/README.md) | WCAG 2.2 contrast of the colour roles | Inspector |

## Inspector example

| Suite | What it covers | CI |
|---|---|---|
| [inspector_qml](inspector_qml/README.md) | the Inspector's models, input and windows | Inspector |
| [inspector_tcp](inspector_tcp/README.md) | the Inspector over loopback TCP | Inspector |
| [inspector_serial](inspector_serial/README.md) | the Inspector over a serial port on host PTYs | Inspector |

## Browser

| Suite | What it covers | CI |
|---|---|---|
| [web_configurator](web_configurator/README.md) | the installed browser Configurator | Web |
| [session_provider](session_provider/README.md) | the Session providers and independent views | Web |
| [watchlist_scaling](watchlist_scaling/README.md) | a 65-Field Watchlist | Web |
| [web_element](web_element/README.md) | the custom element, SSR and types | Web |
| [websocket_transport](websocket_transport/README.md) | the WebSocket carrier and lease | Web |
| [web_assets](web_assets) | the exported deploy assets | Web |
| [structured_client](structured_client/README.md) | the Descriptor and payload file tools | Web |
| [web_device_starter](web_device_starter/README.md) | the own-device starter in a browser | Web |
| [web_type_names](web_type_names/README.md) | descriptor v3.1 named types and groups in the browser | Web |

## Package and tools

| Suite | What it covers | CI |
|---|---|---|
| [packages](packages/README.md) | the layers and every configuration of the package | QML |
| [api_listing](api_listing/run.py) | what `tools/api_listing/check.py` allows and refuses against a base | QML |
| [qml_package](qml_package/README.md) | the installed pure Qt view | Qt |
| [project_starter](project_starter/README.md) | the project creator | Web and QML |
| [install_packages](install_packages/run.py) | the options of `tools/install_packages.py` | Web |
| [archive](archive/run.py) | the archive of a release and its `Install.bat` or `install.sh`, with a stand-in for the build: what is missing, refused folders, an installation of before that stays whole, everything that may break it off | in 15 minutes (Linux), and a job of its own on Windows |
