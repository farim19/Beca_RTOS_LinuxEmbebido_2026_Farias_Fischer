#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <arpa/inet.h>

#define PUERTO 9000
#define IP_SERVIDOR "10.0.0.2" // La IP de su BeagleBone

int main() {
    int socket_cliente;
    struct sockaddr_in direccion_servidor;
    int numero_a_enviar, respuesta_servidor;

    // 1. Crear el Socket
    socket_cliente = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_cliente == -1) {
        perror("Error al crear el socket");
        exit(1);
    }

    // 2. Configurar hacia dónde nos vamos a conectar
    direccion_servidor.sin_family = AF_INET;
    direccion_servidor.sin_port = htons(PUERTO);
    direccion_servidor.sin_addr.s_addr = inet_addr(IP_SERVIDOR);

    // 3. Conectar al servidor
    printf("[LOG] Conectando al servidor %s en el puerto %d...\n", IP_SERVIDOR, PUERTO);
    if (connect(socket_cliente, (struct sockaddr *)&direccion_servidor, sizeof(direccion_servidor)) < 0) {
        perror("Error de conexión. ¿Está corriendo el servidor en la placa?");
        exit(1);
    }
    printf("[LOG] ¡Conectado!\n\n");

    // 4. Pedir número al usuario
    printf("Ingrese un número entero para enviar al servidor: ");
    scanf("%d", &numero_a_enviar);

    // 5. Enviar el número
    printf("[LOG] Enviando número: %d...\n", numero_a_enviar);
    send(socket_cliente, &numero_a_enviar, sizeof(numero_a_enviar), 0);

    // 6. Esperar la respuesta (bloqueante)
    recv(socket_cliente, &respuesta_servidor, sizeof(respuesta_servidor), 0);
    
    // 7. Mostrar el resultado final
    printf("\n=== RESULTADO ===\n");
    printf("El servidor calculó el cuadrado y devolvió: %d\n", respuesta_servidor);
    printf("=================\n");

    // 8. Cerrar conexión
    close(socket_cliente);
    return 0;
}