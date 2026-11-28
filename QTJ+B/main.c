#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <fcntl.h>
#include <termios.h>

// Pines mapeados para los 4 botones (P8_11, P8_12, P8_15, P8_16)
int pines_botones[] = {45, 44, 47, 46};
int num_botones = 4;

// Función para inicializar los pines digitales como entrada
void setup_gpio(int gpio) {
    char buffer[256];
    int fd = open("/sys/class/gpio/export", O_WRONLY);
    if (fd != -1) {
        sprintf(buffer, "%d", gpio);
        write(fd, buffer, strlen(buffer));
        close(fd);
    }
    usleep(100000); 

    sprintf(buffer, "/sys/class/gpio/gpio%d/direction", gpio);
    fd = open(buffer, O_WRONLY);
    if (fd != -1) {
        write(fd, "in", 2);
        close(fd);
    }
}

// Función para leer un botón (Lógica invertida/Pull-Up)
int leer_boton(int gpio) {
    char buffer[256];
    char val;
    int fd;

    sprintf(buffer, "/sys/class/gpio/gpio%d/value", gpio);
    fd = open(buffer, O_RDONLY);
    if (fd == -1) return 0;
    
    read(fd, &val, 1);
    close(fd);
    return (val == '0') ? 1 : 0; 
}

// Función ACTUALIZADA para leer el ADC en Debian moderno
int leer_adc(int canal) {
    FILE *fp;
    char comando[256];
    int valor_raw = 0;
    int milivoltios = 0;

    // Ruta nueva para Linux modernos
    sprintf(comando, "cat /sys/bus/iio/devices/iio:device0/in_voltage%d_raw 2>/dev/null", canal);
    fp = popen(comando, "r");
    if (fp != NULL) {
        if (fscanf(fp, "%d", &valor_raw) == 1) {
            // El ADC es de 12 bits (0 a 4095). Lo mapeamos a 1800 mV (1.8V)
            milivoltios = (valor_raw * 1800) / 4095;
        }
        pclose(fp);
    }
    return milivoltios; 
}

// Configurar el puerto serie (USB emulado)
int setup_serial(const char* puerto) {
    int fd = open(puerto, O_RDWR | O_NOCTTY | O_NDELAY);
    if (fd == -1) {
        perror("Error abriendo el puerto serie");
        return -1;
    }
    
    struct termios opciones;
    tcgetattr(fd, &opciones);
    
    cfsetispeed(&opciones, B115200);
    cfsetospeed(&opciones, B115200);
    
    opciones.c_cflag |= (CLOCAL | CREAD);
    opciones.c_cflag &= ~PARENB;
    opciones.c_cflag &= ~CSTOPB;
    opciones.c_cflag &= ~CSIZE;
    opciones.c_cflag |= CS8;
    
    opciones.c_lflag &= ~(ICANON | ECHO | ECHOE | ISIG);
    opciones.c_oflag &= ~OPOST;
    
    tcsetattr(fd, TCSANOW, &opciones);
    return fd;
}

int main() {
    int val_x, val_y;
    int estado_b[4]; 
    char paquete[64];

    // INICIALIZACIÓN (Ya no cargamos el cape-bone-iio)
    for (int i = 0; i < num_botones; i++) setup_gpio(pines_botones[i]);

    int fd_serial = setup_serial("/dev/ttyGS0"); 
    if (fd_serial == -1) return -1;

    while (1) {
        val_x = leer_adc(0); 
        val_y = leer_adc(1); 

        for (int i = 0; i < num_botones; i++) {
            estado_b[i] = leer_boton(pines_botones[i]);
        }

        // Armamos el paquete y enviamos
        sprintf(paquete, "X:%04d,Y:%04d,B:%d%d%d%d\n", 
                val_x, val_y, 
                estado_b[0], estado_b[1], estado_b[2], estado_b[3]);
        
        write(fd_serial, paquete, strlen(paquete));
        
        usleep(50000); // 20 Hz
    }

    close(fd_serial);
    return 0;
}