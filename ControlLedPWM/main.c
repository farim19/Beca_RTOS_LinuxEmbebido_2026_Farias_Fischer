#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main() {
    char input[10];
    int porcentaje;
    long duty_cycle;
    long periodo = 1000000; // Periodo de 1 millón de nanosegundos = 1 kHz (Ideal para LEDs)
    char comando[256];
    
    printf("Inicializando hardware...\n");
    printf("--- Control de Brillo PWM (Pin P9_14) ---\n");
 
    // 1. Cargar el Device Tree Overlay general de PWM
    system("sh -c 'echo am33xx_pwm > /sys/devices/bone_capemgr.9/slots 2>/dev/null'");
    
    // 2. Cargar el Overlay específico para el pin P9_14
    system("sh -c 'echo bone_pwm_P9_14 > /sys/devices/bone_capemgr.9/slots 2>/dev/null'");
    
    // Pausa para estabilizar
    system("sleep 1"); 

    // 3. Configurar el Periodo (Usando la ruta exacta con .15)
    sprintf(comando, "sh -c 'echo %ld > /sys/devices/ocp.3/pwm_test_P9_14.15/period'", periodo);
    system(comando);

    // 4. Iniciar con el LED apagado (Duty = 0)
    system("sh -c 'echo 0 > /sys/devices/ocp.3/pwm_test_P9_14.15/duty'");
    
    // 5. Encender el módulo PWM
    system("sh -c 'echo 1 > /sys/devices/ocp.3/pwm_test_P9_14.15/run'");

    printf("\nSistema listo.\n");
    printf("Escribí un número del 0 al 100 para ajustar el brillo, o 'salir'.\n\n");

    // Bucle interactivo
    while(1) {
        printf("Brillo %%> ");
        scanf("%9s", input);

        if (strcmp(input, "salir") == 0) {
            printf("Apagando LED y saliendo...\n");
            system("sh -c 'echo 0 > /sys/devices/ocp.3/pwm_test_P9_14.15/duty'");
            break;
        }

        porcentaje = atoi(input);

        if (porcentaje >= 0 && porcentaje <= 100) {
            
            duty_cycle = (porcentaje * periodo) / 100;

            // Enviar el nuevo valor usando la ruta exacta
            sprintf(comando, "sh -c 'echo %ld > /sys/devices/ocp.3/pwm_test_P9_14.15/duty'", duty_cycle);
            system(comando);
            
            printf(" -> Brillo ajustado al %d%%\n", porcentaje);
            
        } else {
            printf(" -> Error: Por favor ingresá un número entre 0 y 100.\n");
        }
    }

    return 0;
}