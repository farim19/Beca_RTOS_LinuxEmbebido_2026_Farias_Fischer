#include "mainwindow.h"
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QWidget>
#include <QStringList>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    // --- 1. DIBUJAMOS LA INTERFAZ ---
    QWidget *widgetCentral = new QWidget(this);
    QVBoxLayout *layoutPrincipal = new QVBoxLayout(widgetCentral);

    QLabel *titulo = new QLabel("Monitor de BeagleBone: Joystick y Botones", this);
    titulo->setStyleSheet("font-size: 20px; font-weight: bold;");
    titulo->setAlignment(Qt::AlignCenter);
    layoutPrincipal->addWidget(titulo);

    // Ejes Analógicos (Max 1800 mV según el hardware de BBB)
    barraX = new QProgressBar(this);
    barraX->setRange(0, 1800);
    barraX->setFormat("Eje X: %v mV");

    barraY = new QProgressBar(this);
    barraY->setRange(0, 1800);
    barraY->setFormat("Eje Y: %v mV");

    layoutPrincipal->addWidget(barraX);
    layoutPrincipal->addWidget(barraY);

    // Botones Digitales
    QHBoxLayout *layoutBotones = new QHBoxLayout();
    for (int i = 0; i < 4; ++i) {
        etiquetasBotones[i] = new QLabel(QString("B%1").arg(i + 1), this);
        etiquetasBotones[i]->setAlignment(Qt::AlignCenter);
        etiquetasBotones[i]->setStyleSheet("background-color: gray; color: white; padding: 20px; border-radius: 5px; font-weight: bold;");
        layoutBotones->addWidget(etiquetasBotones[i]);
    }
    layoutPrincipal->addLayout(layoutBotones);

    estadoConexion = new QLabel("Conectando...", this);
    layoutPrincipal->addWidget(estadoConexion);

    setCentralWidget(widgetCentral);
    resize(400, 250);

    // --- 2. CONFIGURAMOS EL PUERTO SERIE ---
    puertoSerie = new QSerialPort(this);

    // IMPORTANTE: En Linux Mint, si conectás la BeagleBone por USB, el puerto serie suele ser ttyACM0 o ttyUSB0.
    puertoSerie->setPortName("ttyACM0");
    puertoSerie->setBaudRate(QSerialPort::Baud115200);
    puertoSerie->setDataBits(QSerialPort::Data8);
    puertoSerie->setParity(QSerialPort::NoParity);
    puertoSerie->setStopBits(QSerialPort::OneStop);
    puertoSerie->setFlowControl(QSerialPort::NoFlowControl);

    if (puertoSerie->open(QIODevice::ReadOnly)) {
        estadoConexion->setText("Conectado a " + puertoSerie->portName());
        estadoConexion->setStyleSheet("color: green; font-weight: bold;");
        connect(puertoSerie, &QSerialPort::readyRead, this, &MainWindow::leerDatosSerie);
    } else {
        estadoConexion->setText("Error: No se pudo abrir el puerto serie");
        estadoConexion->setStyleSheet("color: red; font-weight: bold;");
    }
}

MainWindow::~MainWindow()
{
    if (puertoSerie->isOpen()) puertoSerie->close();
}

// --- 3. LECTURA Y ACTUALIZACIÓN EN TIEMPO REAL ---
void MainWindow::leerDatosSerie()
{
    while (puertoSerie->canReadLine()) {
        QByteArray linea = puertoSerie->readLine().trimmed();
        QString cadena = QString::fromUtf8(linea);

        // Esperamos el paquete exacto: "X:0900,Y:1800,B:1010"
        QStringList partes = cadena.split(",");

        if (partes.size() == 3) {
            int valX = partes[0].mid(2).toInt();     // Ignora "X:"
            int valY = partes[1].mid(2).toInt();     // Ignora "Y:"
            QString botones = partes[2].mid(2);      // Obtiene "1010"

            barraX->setValue(valX);
            barraY->setValue(valY);

            // Colorear los botones según su estado (1 = Verde/Apretado, 0 = Gris/Suelto)
            for (int i = 0; i < 4 && i < botones.length(); ++i) {
                if (botones[i] == '1') {
                    etiquetasBotones[i]->setStyleSheet("background-color: #27ae60; color: white; padding: 20px; border-radius: 5px; font-weight: bold;");
                } else {
                    etiquetasBotones[i]->setStyleSheet("background-color: gray; color: white; padding: 20px; border-radius: 5px; font-weight: bold;");
                }
            }
        }
    }
}
