
#define _GNU_SOURCE

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <signal.h>
#include <ctype.h>
#include <math.h>

#include <arpa/inet.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <sys/file.h>

#define PORT 5000
#define BACKLOG 20
#define BUFFER_SIZE 256
#define ID_SIZE 32
#define LOG_DIR "registros"

// Evitar procesos zombie
void sigchld_handler(int signo)
{
    (void)signo;

    int saved_errno = errno;

    while (waitpid(-1, NULL, WNOHANG) > 0);

    errno = saved_errno;
}

// Leer una trama completa hasta \n
int read_line(int fd, char *buffer, size_t size)
{
    size_t pos = 0;
    int overflow = 0;

    while (1)
    {
        char c;

        ssize_t n = recv(fd, &c, 1, 0);

        if (n == 0)
            return pos == 0 && !overflow ? 0 :
                   overflow ? -2 : (int)pos;

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            return -1;
        }

        if (c == '\n')
            break;

        if (c == '\r')
            continue;

        if (pos < size - 1)
            buffer[pos++] = c;
        else
            overflow = 1;
    }

    buffer[pos] = '\0';

    return overflow ? -2 : (int)pos;
}

// Enviar una respuesta completa
int send_all(int fd, const char *data)
{
    size_t len = strlen(data);
    size_t sent = 0;

    while (sent < len)
    {
        ssize_t n = send(fd, data + sent,
                         len - sent, MSG_NOSIGNAL);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            return -1;
        }

        sent += (size_t)n;
    }

    return 0;
}

// Validar identificador del ESP32
int validar_id(const char *id)
{
    if (id[0] == '\0')
        return 0;

    for (int i = 0; id[i] != '\0'; i++)
    {
        if (!isalnum((unsigned char)id[i]) &&
            id[i] != '_' && id[i] != '-')
            return 0;
    }

    return 1;
}

// Guardar trama en archivo correspondiente
int guardar_trama(const char *id, const char *mensaje)
{
    char filename[128];

    snprintf(filename, sizeof(filename),
             LOG_DIR "/%s.txt", id);

    // Abrir archivo en modo append
    int fd = open(filename,
                  O_WRONLY | O_CREAT | O_APPEND,
                  0644);

    if (fd < 0)
    {
        perror("open archivo");
        return -1;
    }

    // Bloqueo para evitar escrituras simultaneas
    if (flock(fd, LOCK_EX) < 0)
    {
        perror("flock");
        close(fd);
        return -1;
    }

    char linea[BUFFER_SIZE + 2];

    int len = snprintf(linea, sizeof(linea),
                       "%s\n", mensaje);

    int resultado = 0;
    int total = 0;

    while (total < len)
    {
        ssize_t n = write(fd, linea + total, len - total);

        if (n < 0)
        {
            if (errno == EINTR)
                continue;

            perror("write");
            resultado = -1;
            break;
        }

        total += (int)n;
    }

    flock(fd, LOCK_UN);
    close(fd);

    return resultado;
}

// Procesar datos recibidos
void procesar_mensaje(char *mensaje, int client_fd)
{
    char id[32];
    float temperatura;
    float humedad;
    char extra;

    int campos = sscanf(mensaje,
        "ID=%31[^;];TEMP=%f;HUM=%f%c",
        id, &temperatura, &humedad, &extra);

    if (campos != 3)
    {
        printf("Mensaje invalido: %s\n", mensaje);
        send_all(client_fd, "ERROR:FORMATO\n");
        return;
    }

    if (temperatura < -40.0f || temperatura > 80.0f ||
        humedad < 0.0f || humedad > 100.0f)
    {
        printf("Mediciones fuera de rango: %s\n", id);
        send_all(client_fd, "ERROR:VALORES\n");
        return;
    }

    // Guardar trama recibida
    if (guardar_trama(id, mensaje) < 0)
    {
        send_all(client_fd, "ERROR:ARCHIVO\n");
        return;
    }

    printf("\n--------------------------------\n");
    printf("Dispositivo : %s\n", id);
    printf("Temperatura : %.1f °C\n", temperatura);
    printf("Humedad     : %.1f %%\n", humedad);
    printf("--------------------------------\n");

    char respuesta[64];

    snprintf(respuesta, sizeof(respuesta),
             "OK:%s\n", id);

    send_all(client_fd, respuesta);
}

// Atender a cada ESP32
void atender_cliente(int client_fd)
{
    char buffer[BUFFER_SIZE];

    printf("[HIJO %d] Cliente conectado\n", getpid());
    fflush(stdout);

    while (1)
    {
        int n = read_line(client_fd, buffer, sizeof(buffer));

        if (n == 0)
            break;

        if (n < 0)
        {
            perror("recv");
            break;
        }

        printf("[HIJO %d] Mensaje recibido\n", getpid());

        procesar_mensaje(buffer, client_fd);
    }

    printf("[HIJO %d] Cliente desconectado\n", getpid());
    fflush(stdout);
}

int main(void)
{
    int server_fd;
    int client_fd;
    int opt = 1;

    struct sockaddr_in server_addr;
    struct sockaddr_in client_addr;

    socklen_t client_len;

    // Configurar SIGCHLD
    struct sigaction sa;

    memset(&sa, 0, sizeof(sa));

    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART | SA_NOCLDSTOP;

    if (sigaction(SIGCHLD, &sa, NULL) < 0)
    {
        perror("sigaction");
        return EXIT_FAILURE;
    }

    // Crear socket TCP
    server_fd = socket(AF_INET, SOCK_STREAM, 0);

    if (server_fd < 0)
    {
        perror("socket");
        return EXIT_FAILURE;
    }

    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR,
               &opt, sizeof(opt));

    // Configurar direccion
    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_addr.s_addr = INADDR_ANY;
    server_addr.sin_port = htons(PORT);

    // Bind
    if (bind(server_fd,
             (struct sockaddr *)&server_addr,
             sizeof(server_addr)) < 0)
    {
        perror("bind");
        close(server_fd);
        return EXIT_FAILURE;
    }

    // Listen
    if (listen(server_fd, BACKLOG) < 0)
    {
        perror("listen");
        close(server_fd);
        return EXIT_FAILURE;
    }

    printf("Servidor TCP escuchando puerto %d\n", PORT);
    fflush(stdout);

    while (1)
    {
        client_len = sizeof(client_addr);

        client_fd = accept(server_fd,
                           (struct sockaddr *)&client_addr,
                           &client_len);

        if (client_fd < 0)
        {
            if (errno == EINTR)
                continue;

            perror("accept");
            continue;
        }

        printf("Nueva conexion desde %s:%d\n",
               inet_ntoa(client_addr.sin_addr),
               ntohs(client_addr.sin_port));

        fflush(stdout);

        pid_t pid = fork();

        if (pid < 0)
        {
            perror("fork");
            close(client_fd);
            continue;
        }

        if (pid == 0)
        {
            // HIJO
            close(server_fd);

            atender_cliente(client_fd);

            close(client_fd);

            _exit(EXIT_SUCCESS);
        }
        else
        {
            // PADRE
            printf("Proceso hijo creado: %d\n", pid);
            fflush(stdout);

            close(client_fd);
        }
    }

    close(server_fd);

    return EXIT_SUCCESS;
}
