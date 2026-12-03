#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <errno.h>
#include <time.h>
#include <ctype.h>
#include <math.h>

#define BUFFER_SIZE 2048
#define MAX_PUERTOS 4
#define MAX_CLIENTES 128

int puertos[MAX_PUERTOS] = {
    5000, 5001, 5002, 5003
};

static void limpiar_nombre_archivo(char *dest, size_t tam, const char *src) {
    size_t i = 0;

    while (*src != '\0' && i + 1 < tam) {
        unsigned char c = (unsigned char)*src++;

        if (isalnum(c) || c == '_' || c == '-' || c == '.') {
            dest[i++] = (char)c;
        } else {
            dest[i++] = '_';
        }
    }

    dest[i] = '\0';
}

static double extraer_double(const char *mensaje, const char *clave) {
    const char *p = strstr(mensaje, clave);
    const char *q;

    if (p == NULL) {
        return NAN;
    }

    q = strchr(p, '=');
    if (q == NULL) {
        q = strchr(p, ':');
    }
    if (q == NULL) {
        return NAN;
    }

    p = q + 1;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') {
        p++;
    }

    char *fin = NULL;
    errno = 0;
    double valor = strtod(p, &fin);

    if (fin == p || errno == ERANGE) {
        return NAN;
    }

    return valor;
}

static void extraer_texto(const char *mensaje, const char *clave, char *dest, size_t tam) {
    const char *p = strstr(mensaje, clave);
    const char *q;

    dest[0] = '\0';
    if (p == NULL) {
        return;
    }

    q = strchr(p, '=');
    if (q == NULL) {
        q = strchr(p, ':');
    }
    if (q == NULL) {
        return;
    }

    p = q + 1;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n' || *p == ':') {
        p++;
    }

    size_t i = 0;
    while (*p != '\0' && *p != '\n' && *p != '\r' &&
           *p != ';' && *p != ',' && *p != ' ' && *p != '\t' &&
           i + 1 < tam) {
        dest[i++] = *p++;
    }
    dest[i] = '\0';
}

static void guardar_datos_cliente(const struct sockaddr_in *cliente, const char *mensaje) {
    char ip[INET_ADDRSTRLEN];
    char nombre_cliente[64];
    char nombre_archivo[256];
    char fecha_hora[64];
    char nombre_limpio[128];
    double temperatura, humedad;
    time_t ahora;
    struct tm *tiempo_local;
    FILE *archivo;

    memset(nombre_cliente, 0, sizeof(nombre_cliente));
    memset(fecha_hora, 0, sizeof(fecha_hora));
    memset(nombre_limpio, 0, sizeof(nombre_limpio));

    inet_ntop(AF_INET, &cliente->sin_addr, ip, sizeof(ip));

    extraer_texto(mensaje, "cliente", nombre_cliente, sizeof(nombre_cliente));
    if (nombre_cliente[0] == '\0') {
        snprintf(nombre_cliente, sizeof(nombre_cliente), "%s_%d", ip, ntohs(cliente->sin_port));
    }

    if (mkdir("clientes", 0777) != 0 && errno != EEXIST) {
        perror("Error creando carpeta clientes");
        return;
    }

    limpiar_nombre_archivo(nombre_limpio, sizeof(nombre_limpio), nombre_cliente);
    snprintf(nombre_archivo, sizeof(nombre_archivo), "clientes/%s.txt", nombre_limpio);

    time(&ahora);
    tiempo_local = localtime(&ahora);
    strftime(fecha_hora, sizeof(fecha_hora), "%Y-%m-%d %H:%M:%S", tiempo_local);

    temperatura = extraer_double(mensaje, "temperatura");
    if (isnan(temperatura)) {
        temperatura = extraer_double(mensaje, "temp");
    }

    humedad = extraer_double(mensaje, "humedad");
    if (isnan(humedad)) {
        humedad = extraer_double(mensaje, "hum");
    }

    if (isnan(temperatura)) temperatura = 0.0;
    if (isnan(humedad)) humedad = 0.0;

    archivo = fopen(nombre_archivo, "a");
    if (archivo == NULL) {
        perror("Error abriendo archivo del cliente");
        return;
    }

    fprintf(archivo,
            "temperatura=%.2f; humedad=%.2f; cliente=%s; fecha_hora=%s; ip=%s; puerto=%d\n",
            temperatura, humedad, nombre_cliente, fecha_hora, ip, ntohs(cliente->sin_port));

    fclose(archivo);
}

int main(void) {
    int sockets[MAX_PUERTOS];
    int clientes[MAX_CLIENTES];
    struct sockaddr_in servidor, cliente;
    socklen_t cliente_len;
    fd_set conjunto_lectura;
    int max_fd;
    int actividad;

    char buffer[BUFFER_SIZE];
    char mensaje[BUFFER_SIZE + 1];

    int num_clientes = 0;

    // Crear sockets TCP para cada puerto
    for (int i = 0; i < MAX_PUERTOS; i++) {
        sockets[i] = socket(AF_INET, SOCK_STREAM, 0);
        if (sockets[i] < 0) {
            perror("Error creando socket TCP");
            return 1;
        }

        int opt = 1;
        if (setsockopt(sockets[i], SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
            perror("Error en setsockopt");
            close(sockets[i]);
            return 1;
        }

        memset(&servidor, 0, sizeof(servidor));
        servidor.sin_family = AF_INET;
        servidor.sin_addr.s_addr = INADDR_ANY;
        servidor.sin_port = htons(puertos[i]);

        if (bind(sockets[i], (struct sockaddr *)&servidor, sizeof(servidor)) < 0) {
            perror("Error en bind");
            close(sockets[i]);
            return 1;
        }

        if (listen(sockets[i], 10) < 0) {
            perror("Error en listen");
            close(sockets[i]);
            return 1;
        }

        printf("Escuchando TCP en puerto: %d\n", puertos[i]);
    }

    printf("\nServidor TCP multipuerto iniciado...\n");

    while (1) {
        FD_ZERO(&conjunto_lectura);
        max_fd = 0;

        for (int i = 0; i < MAX_PUERTOS; i++) {
            FD_SET(sockets[i], &conjunto_lectura);
            if (sockets[i] > max_fd) {
                max_fd = sockets[i];
            }
        }

        for (int i = 0; i < num_clientes; i++) {
            FD_SET(clientes[i], &conjunto_lectura);
            if (clientes[i] > max_fd) {
                max_fd = clientes[i];
            }
        }

        actividad = select(max_fd + 1, &conjunto_lectura, NULL, NULL, NULL);

        if (actividad < 0) {
            perror("Error en select");
            continue;
        }

        // Aceptar nuevas conexiones
        for (int i = 0; i < MAX_PUERTOS; i++) {
            if (FD_ISSET(sockets[i], &conjunto_lectura)) {
                cliente_len = sizeof(cliente);

                int fd_cliente = accept(sockets[i], (struct sockaddr *)&cliente, &cliente_len);
                if (fd_cliente < 0) {
                    perror("Error en accept");
                    continue;
                }

                if (num_clientes >= MAX_CLIENTES) {
                    printf("Máximo de clientes alcanzado. Se rechaza conexión.\n");
                    close(fd_cliente);
                    continue;
                }

                clientes[num_clientes++] = fd_cliente;

                printf("\nCliente TCP conectado desde %s:%d\n",
                       inet_ntoa(cliente.sin_addr),
                       ntohs(cliente.sin_port));
            }
        }

        // Leer datos de clientes conectados
        for (int i = 0; i < num_clientes; i++) {
            int fd = clientes[i];

            if (!FD_ISSET(fd, &conjunto_lectura)) {
                continue;
            }

            memset(buffer, 0, sizeof(buffer));
            int bytes = recv(fd, buffer, sizeof(buffer) - 1, 0);

            if (bytes <= 0) {
                // Cliente desconectado
                struct sockaddr_in info;
                socklen_t len = sizeof(info);
                getpeername(fd, (struct sockaddr *)&info, &len);

                printf("Cliente desconectado: %s:%d\n",
                       inet_ntoa(info.sin_addr),
                       ntohs(info.sin_port));

                close(fd);

                // Eliminar cliente del arreglo
                for (int j = i; j < num_clientes - 1; j++) {
                    clientes[j] = clientes[j + 1];
                }
                num_clientes--;
                i--;
                continue;
            }

            memset(mensaje, 0, sizeof(mensaje));
            memcpy(mensaje, buffer, bytes);
            mensaje[bytes] = '\0';

            struct sockaddr_in direccion_cliente;
            socklen_t len = sizeof(direccion_cliente);
            getpeername(fd, (struct sockaddr *)&direccion_cliente, &len);

            guardar_datos_cliente(&direccion_cliente, mensaje);

            printf("\n-----------------------------\n");
            printf("Socket cliente: %d\n", fd);
            printf("IP cliente: %s\n", inet_ntoa(direccion_cliente.sin_addr));
            printf("Puerto cliente: %d\n", ntohs(direccion_cliente.sin_port));
            printf("Bytes recibidos: %d\n", bytes);
            printf("Contenido: %s\n", mensaje);
            printf("-----------------------------\n");
            fflush(stdout);
        }
    }

    // Cerrar sockets
    for (int i = 0; i < MAX_PUERTOS; i++) {
        close(sockets[i]);
    }

    for (int i = 0; i < num_clientes; i++) {
        close(clientes[i]);
    }

    return 0;
}