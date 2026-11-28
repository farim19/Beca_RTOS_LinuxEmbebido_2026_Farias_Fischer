#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

int main() {
    int fd;

    // 1. Apagar el "trigger" (el control automático del Kernel)
    fd = open("/sys/class/leds/beaglebone:green:usr3/trigger", O_WRONLY);
    if (fd < 0) {
        printf("Error al abrir el LED. ¿Te acordaste de usar sudo?\n");
        return 1;
    }
    write(fd, "none", 4);
    close(fd);

    printf("Iniciando parpadeo del LED USR3. Presioná Ctrl+C para salir.\n");
    
    // 2. Bucle infinito de parpadeo (cada medio segundo)
    while(1) {
        // Encender
        fd = open("/sys/class/leds/beaglebone:green:usr3/brightness", O_WRONLY);
        write(fd, "1", 1); 
        close(fd);
        usleep(500000);

        // Apagar
        fd = open("/sys/class/leds/beaglebone:green:usr3/brightness", O_WRONLY);
        write(fd, "0", 1); 
        close(fd);
        usleep(500000);
    }

    return 0;
}