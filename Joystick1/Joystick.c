#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

// Función para leer un canal ADC usando popen (Para lidiar con el comodín del helper)
int leer_adc(int canal) {
    FILE *fp;
    char comando[256];
    int valor = 0;

    sprintf(comando, "cat /sys/devices/ocp.3/helper.*/AIN%d 2>/dev/null", canal);
    fp = popen(comando, "r");
    
    if (fp != NULL) {
        fscanf(fp, "%d", &valor);
        pclose(fp);
    }
    
    // El driver devuelve milivoltios (0 a ~1800)
    return valor;
}

int main() {
    int val_x, val_y;

    printf("--- Monitor de Joystick HW-504 (Solo Ejes Analógicos) ---\n");
    printf("Inicializando hardware...\n");

    // 1. Cargar el driver analógico
    system("sh -c 'echo cape-bone-iio > /sys/devices/bone_capemgr.9/slots 2>/dev/null'");
    
    system("sleep 1"); // Tiempo para que el Kernel cree las carpetas

    printf("Sistema listo. Presioná Ctrl+C para salir.\n\n");

    while (1) {
        // Leer los dos ejes
        val_x = leer_adc(0); // AIN0 (Pin P9_39)
        val_y = leer_adc(1); // AIN1 (Pin P9_40)

        // Imprimir en consola actualizando la misma línea
        printf("Eje X: %4d mV | Eje Y: %4d mV   \r", val_x, val_y);
        
        fflush(stdout);
        usleep(50000); // Frecuencia de muestreo de 20 Hz
    }

    return 0;
}