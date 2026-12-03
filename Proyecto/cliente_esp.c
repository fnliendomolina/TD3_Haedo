
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32

#include <winsock2.h>
#include <ws2tcpip.h>

#pragma comment(lib, "Ws2_32.lib")

typedef SOCKET socket_t;

#define CLOSE_SOCKET closesocket
#define INVALID_SOCK INVALID_SOCKET

#else

#include <unistd.h>
#include <errno.h>
#include <arpa/inet.h>
#include <sys/socket.h>

typedef int socket_t;

#define CLOSE_SOCKET close
#define INVALID_SOCK (-1)

#endif

//#define SERVER_IP "192.168.1.3"
#define SERVER_IP "172.24.109.235"
#define SERVER_PORT_UDP 5001

#define INTERVAL 5

#define BUFFER_SIZE 128

char* DEVICE_ID = "ESP32_02";

// Enviar todos los bytes
int send_all(socket_t sock, const char *data, size_t len)
{
    size_t total = 0;

    while (total < len)
    {
#ifdef _WIN32
        int n = send(sock, data + total,
                     (int)(len - total), 0);
#else
        ssize_t n = send(sock, data + total,
                         len - total, MSG_NOSIGNAL);
#endif

        if (n <= 0)
            return -1;

        total += (size_t)n;
    }

    return 0;
}

// Recibir una linea completa
int recv_line(socket_t sock, char *buffer, size_t size)
{
    size_t pos = 0;

    while (pos < size - 1)
    {
        char c;

#ifdef _WIN32
        int n = recv(sock, &c, 1, 0);
#else
        ssize_t n = recv(sock, &c, 1, 0);
#endif

        if (n <= 0)
            return -1;

        if (c == '\n')
            break;

        if (c != '\r')
            buffer[pos++] = c;
    }

    buffer[pos] = '\0';

    return (int)pos;
}

int main(int argc, char **argv)
{
    socket_t sockfd;
    struct sockaddr_in server_addr;

    if (argc != 2) {
        fprintf(stderr, "Indique dispositivo\n");
        return EXIT_FAILURE;
    }

    DEVICE_ID = argv[1];

#ifdef _WIN32

    WSADATA wsa;

    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
    {
        printf("Error inicializando Winsock\n");
        return 1;
    }

#endif

    // Crear socket UDP
    sockfd = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);

    if (sockfd == INVALID_SOCK)
    {
        printf("Error creando socket\n");
        return 1;
    }

    memset(&server_addr, 0, sizeof(server_addr));

    server_addr.sin_family = AF_INET;
    server_addr.sin_port = htons(SERVER_PORT_UDP);

    if (inet_pton(AF_INET, SERVER_IP,
                  &server_addr.sin_addr) != 1)
    {
        printf("IP del servidor invalida\n");
        CLOSE_SOCKET(sockfd);
        return 1;
    }

    // Conectar al servidor
    printf("Conectando con %s:%d...\n",
           SERVER_IP, SERVER_PORT_UDP);

    if (connect(sockfd,
                (struct sockaddr *)&server_addr,
                sizeof(server_addr)) != 0)
    {
        printf("No se pudo conectar al servidor\n");

        CLOSE_SOCKET(sockfd);

#ifdef _WIN32
        WSACleanup();
#endif

        return 1;
    }

    printf("Conexion establecida!\n");

    srand((unsigned int)time(NULL));

    while (1)
    {
        float temperatura =
            20.0f + (rand() % 150) / 10.0f;

        float humedad =
            40.0f + (rand() % 500) / 10.0f;

        char payload[BUFFER_SIZE];
        char response[BUFFER_SIZE];

        // Construir trama identica al ESP32
        snprintf(payload, sizeof(payload),
                 "ID=%s;TEMP=%.1f;HUM=%.1f\n",
                 DEVICE_ID, temperatura, humedad);

        // Enviar trama completa
        if (sendto(sockfd, payload, strlen(payload), 0, (struct sockaddr *)&server_addr, sizeof(server_addr)) < 0)
        {
            printf("Error enviando datos\n");
            break;
        }

        printf("\nEnviado: %s", payload);

#ifdef _WIN32
        Sleep(INTERVAL * 1000);
#else
        sleep(INTERVAL);
#endif
    }

    CLOSE_SOCKET(sockfd);

#ifdef _WIN32
    WSACleanup();
#endif

    return 0;
}
