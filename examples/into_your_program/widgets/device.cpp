    auto *temperature = new QLabel(this);
    statusBar()->addPermanentWidget(temperature);
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, temperature] {
        if (!device.ready() && !device.connecting()) // not there yet, or gone: it is looked for again
            device.connectTcpReference("127.0.0.1", 5577);
        device.endpoint("room/Temperature").read<double>(this, [temperature](const auto &now) {
            temperature->setText(now ? QString::number(now.value(), 'f', 1) : now.problem());
        });
    });
    timer->start(500);
