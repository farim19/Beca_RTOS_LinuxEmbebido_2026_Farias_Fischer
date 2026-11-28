#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>

#define PUERTO 9000

int main() {
    int socket_servidor, socket_cliente;
    struct sockaddr_in direccion_servidor, direccion_cliente;
    socklen_t tamano_direccion = sizeof(direccion_cliente);
    int numero_recibido, numero_cuadrado;

    // 1. Crear el Socket (Dominio IPv4, Tipo TCP)
    socket_servidor = socket(AF_INET, SOCK_STREAM, 0);
    if (socket_servidor == -1) {
        perror("Error al crear el socket");
        exit(1);
    }

    // 2. Configurar la dirección y puerto
    direccion_servidor.sin_family = AF_INET;
    direccion_servidor.sin_addr.s_addr = INADDR_ANY; // Escuchar en cualquier IP de la placa
    direccion_servidor.sin_port = htons(PUERTO); // Convertir puerto al formato de red

    // 3. Unir el socket al puerto (Bind)
    if (bind(socket_servidor, (struct sockaddr *)&direccion_servidor, sizeof(direccion_servidor)) < 0) {
        perror("Error en el bind");
        exit(1);
    }

    // 4. Ponerse a escuchar conexiones entrantes
    listen(socket_servidor, 3); // Puede tener hasta 3 clientes en cola
    printf("[LOG] Servidor iniciado. Escuchando en el puerto %d...\n", PUERTO);

    while (1) {
        // 5. Aceptar la conexión de un cliente
        socket_cliente = accept(socket_servidor, (struct sockaddr *)&direccion_cliente, &tamano_direccion);
        if (socket_cliente < 0) {
            perror("Error al aceptar conexión");
            continue; // Si falla uno, sigue esperando a otro
        }

        // LOG: Mostrar la IP del cliente que se conectó
        printf("[LOG] Cliente conectado desde IP: %s\n", inet_ntoa(direccion_cliente.sin_addr));

        // 6. Recibir el número (esperamos un entero de 4 bytes)
        if (recv(socket_cliente, &numero_recibido, sizeof(numero_recibido), 0) > 0) {
            printf("[LOG] Número recibido del cliente: %d\n", numero_recibido);

            // 7. Procesar el dato (Elevar al cuadrado)
            numero_cuadrado = numero_recibido * numero_recibido;
            printf("[LOG] Calculando cuadrado: %d\n", numero_cuadrado);

            // 8. Enviar la respuesta de vuelta al cliente
            send(socket_cliente, &numero_cuadrado, sizeof(numero_cuadrado), 0);
            printf("[LOG] Respuesta enviada.\n\n");
        }

        // 9. Cerrar el socket de ESTE cliente y volver a escuchar
        close(socket_cliente);
    }

    close(socket_servidor);
    return 0;
}