#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSerialPort>
#include <QLabel>
#include <QProgressBar>

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void leerDatosSerie();

private:
    QSerialPort *puertoSerie;
    QProgressBar *barraX;
    QProgressBar *barraY;
    QLabel *etiquetasBotones[4];
    QLabel *estadoConexion;
};

#endif // MAINWINDOW_H
