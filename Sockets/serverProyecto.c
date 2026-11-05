
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>

#define BUFFER_SIZE 2048
#define MAX_PUERTOS 4

int puertos[MAX_PUERTOS] = {
    5000, 5001, 5002, 5003
};

int main() {

    int sockets[MAX_PUERTOS];
    struct sockaddr_in servidor, cliente;

    char buffer[BUFFER_SIZE];

    fd_set conjunto;
    int max_fd;

    // Crear un socket para cada puerto
    for (int i = 0; i < MAX_PUERTOS; i++) {

        sockets[i] = socket(AF_INET, SOCK_DGRAM, 0);

        if (sockets[i] < 0) {
            perror("Error creando socket");
            return 1;
        }

        memset(&servidor, 0, sizeof(servidor));

        servidor.sin_family = AF_INET;
        servidor.sin_addr.s_addr = INADDR_ANY;
        servidor.sin_port = htons(puertos[i]);

        if (bind(sockets[i],
                 (struct sockaddr *)&servidor,
                 sizeof(servidor)) < 0) {

            perror("Error en bind");
            close(sockets[i]);
            return 1;
        }

        printf("Escuchando puerto UDP: %d\n", puertos[i]);
    }

    printf("\nServidor UDP multipuerto iniciado...\n");

    // Bucle principal
    while (1) {

        FD_ZERO(&conjunto);

        max_fd = 0;

        // Agregar todos los sockets al conjunto
        for (int i = 0; i < MAX_PUERTOS; i++) {

            FD_SET(sockets[i], &conjunto);

            if (sockets[i] > max_fd)
                max_fd = sockets[i];
        }

        // Esperar actividad en cualquiera de los puertos
        int actividad = select(
            max_fd + 1,
            &conjunto,
            NULL,
            NULL,
            NULL
        );

        if (actividad < 0) {
            perror("Error en select");
            continue;
        }

        // Revisar qué socket recibió información
        for (int i = 0; i < MAX_PUERTOS; i++) {

            if (FD_ISSET(sockets[i], &conjunto)) {

                socklen_t cliente_len = sizeof(cliente);

                int bytes = recvfrom(
                    sockets[i],
                    buffer,
                    sizeof(buffer),
                    0,
                    (struct sockaddr *)&cliente,
                    &cliente_len
                );

                if (bytes < 0) {
                    perror("Error en recvfrom");
                    continue;
                }

                printf("\n-----------------------------\n");

                printf("Puerto destino: %d\n", puertos[i]);

                printf("IP cliente: %s\n",
                       inet_ntoa(cliente.sin_addr));

                printf("Puerto cliente: %d\n",
                       ntohs(cliente.sin_port));

                printf("Bytes recibidos: %d\n", bytes);

                printf("Contenido: ");

                // Mostrar los datos recibidos, incluso si contienen
                // caracteres nulos o no imprimibles.
                fwrite(buffer, 1, bytes, stdout);

                printf("\n-----------------------------\n");

                fflush(stdout);
            }
        }
    }

    // Cerrar sockets
    for (int i = 0; i < MAX_PUERTOS; i++) {
        close(sockets[i]);
    }

    return 0;
}
