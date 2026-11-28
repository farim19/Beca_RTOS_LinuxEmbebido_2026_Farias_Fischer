#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

int main() {
    long periodo = 1000000; // 1 kHz
    long duty_cycle_fisico;
    int adc_mV = 0;
    int porcentaje = 0;
    char comando[256];
    FILE *fp;

    printf("--- Control de PWM con ADC (Lógica Corregida) ---\n");
    printf("Inicializando hardware...\n");

    system("sh -c 'echo am33xx_pwm > /sys/devices/bone_capemgr.9/slots 2>/dev/null'");
    system("sh -c 'echo bone_pwm_P9_14 > /sys/devices/bone_capemgr.9/slots 2>/dev/null'");
    system("sh -c 'echo cape-bone-iio > /sys/devices/bone_capemgr.9/slots 2>/dev/null'");
    
    system("sleep 1"); 

    sprintf(comando, "sh -c 'echo %ld > /sys/devices/ocp.3/pwm_test_P9_14.15/period'", periodo);
    system(comando);
    
    // Arrancamos con el LED apagado (Como es lógica negativa, Duty 100% = Apagado)
    sprintf(comando, "sh -c 'echo %ld > /sys/devices/ocp.3/pwm_test_P9_14.15/duty'", periodo);
    system(comando);
    
    system("sh -c 'echo 1 > /sys/devices/ocp.3/pwm_test_P9_14.15/run'");

    printf("\nSistema listo.\n\n");

    while(1) {
        fp = popen("cat /sys/devices/ocp.3/helper.*/AIN0 2>/dev/null", "r");
        
        if (fp != NULL) {
            // Ahora sabemos que el valor leído está en milivoltios (0 a ~1800)
            if (fscanf(fp, "%d", &adc_mV) == 1) {
                
                // Evitamos que lecturas parásitas pasen de 1800 o bajen de 0
                if (adc_mV > 1800) adc_mV = 1800;
                if (adc_mV < 0) adc_mV = 0;

                // 1. Porcentaje visual para la terminal (escalado a 1800)
                porcentaje = (adc_mV * 100) / 1800;

                // 2. Matemática invertida para el hardware (Lógica Negativa)
                // Si adc_mV es 0 -> duty es 1000000 (LED Apagado)
                // Si adc_mV es 1800 -> duty es 0 (LED Encendido a full)
                duty_cycle_fisico = periodo - (((long)adc_mV * periodo) / 1800);

                // Enviar al sistema
                sprintf(comando, "sh -c 'echo %ld > /sys/devices/ocp.3/pwm_test_P9_14.15/duty'", duty_cycle_fisico);
                system(comando);

                // Imprimir resultados
                printf("ADC: %4d mV | Brillo: %3d%% | Duty Físico: %7ld ns\r", adc_mV, porcentaje, duty_cycle_fisico);
                fflush(stdout); 
            }
            pclose(fp);
        }

        usleep(50000); 
    }

    return 0;
}