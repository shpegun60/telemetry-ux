        {
            auto serial = std::make_unique<telemetry::integration::qt::SerialTransport>();
            serial->setTarget("COM6", 115200);
            device.connectTransport(std::move(serial));
        }
