Telemetry UX @VERSION@: the libraries for a Qt program of your own
============================================================

What it is for: a window on your computer that connects to a device, shows its
values, changes them and draws them. This archive has the sources; they are
built once, for the Qt that you have.

1. You need
     Python 3.10 or newer (on Windows Install.bat can set it up, after asking)
     Qt 6.12, from its installer: https://www.qt.io/download-qt-installer-oss
       on Windows "MinGW 64-bit", on Linux "Desktop"
       below it, under Additional Libraries: Qt Serial Port, Qt Canvas Painter
       on Linux also: sudo apt install cmake ninja-build g++

2. Unpack the whole archive, then
     Windows   double-click Install.bat
     Linux     sh install.sh
   It says what is missing, asks where the libraries shall be, C:\Telemetry for
   one, and takes some minutes. It changes no PATH and no registry. Libraries
   that are there from before stay until the new ones are built.

3. Then
     in the Telemetry client: Device > Your own Qt program...
     or by hand, from step 2 of this page:
     https://github.com/shpegun60/telemetry-ux/blob/v@VERSION@/doc/YourDeviceIn15Minutes.md

Something does not work? Install.bat says where its log is. To take everything
away again, delete the folder of the libraries.

In here: telemetry-ux and telemetry-sdk whole, and of cobs the part that the
serial port is built from. revisions.json names the commits; the repositories
are https://github.com/shpegun60/telemetry-ux, telemetry-sdk and cobs.
All three are under the MIT licence, in LICENSE of each folder. Qt Canvas
Painter, which draws the plots, is under the GPL or comes with a bought Qt: see
"Given to others" on the page above.
