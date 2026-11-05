/* Ejercicio 4 - 6
*****************************************************************************************************************************
Escriba un programa que acceda al dispositivo de audio /dev/dsp, y distribuya la información obtenida en tres instancias child. 
El dispositivo de audio se debe programar para entregar dos canales, cada uno con muestras de 8 bits y a una velocidad de 20000 SPS. 
[OPCION: En caso que su kernel no soporte /dev/dsp, utilizar un archivo .wav]
Cada instancia child llama a una de tres rutinas externas para procesamiento de la señal: echo, fir_low_pass, y delay implementadas en SIMD usando intel intrinsics
Los resultados de la llamada se guardan en sendos archivos: /home/tdiii/echo, /home/tdiii/fir_low_pass, y /home/tdiii/delay, respectivamente.
Utilice un shared memory como recurso para almacenar el audio y un par de semáforos para sincronizar el acceso por parte de los childs. 
Tenga en cuenta que el proceso es en tiempo real. Un child no debe escribir un bloque de datos de audio nuevamente en un archivo una vez que ya lo ha hecho, 
y el proceso padre debe asegurar que todos los childs han leído la información antes de refrescar el buffer de la shared memory con un nuevo bloque de información.
Para no perder información el proceso padre debe monitorear la actividad de los tres childs en forma periódica y si no está funcionando adecuadamente debe terminar 
esa instancia y relanzar una nueva. Si un child termina inesperadamente su ejecución debe relanzar una nueva instancia de ese proceso
*****************************************************************************************************************************
*/

// Nota: Como el delay solo retarda la señal y no tiene efecto auditivo, ademas que la señal de salida es mas grande que la de entrada
// hago que el hijo que llama al delay, en realidad llama el echo pero con otros parametros

/*
*********************************************************************************************************
*                          	              HEADERS
*********************************************************************************************************
*/
#include <stdio.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ipc.h>
#include <sys/shm.h>
#include <sys/sem.h>
#include <errno.h>
#include <string.h>
#include <sys/ioctl.h>
#include "audio_fx.h" // Include para las funciones de echo, fir_low_pass, estructura .wav y coeficientes h para el FIR

/*
*********************************************************************************************************
*                                    DEFINES Y DATOS GLOBALES
*********************************************************************************************************
*/
// Defines para los parametros de los efectos:
#define ECHO_GAIN      0.7f // Ganancia del eco
#define ECHO_DELAY      600 // Delay del eco en ms
#define DELAY_SECONDS  2.0f // Retardo del delay en segundos
#define BLOQUE_LECTURA 4096 // El padre ira leyendo bloques de 4096 bytes, la shared memory sera de este tamaño

// Union que se usa para el valor inicial del contador
union semun 
{
  int val;                         // value  for SETVAL
  struct semid_ds *buf;            // buffer for IPC_STAT, IPC_SET
  unsigned short int *array;       // array  for GETALL, SETALL
  struct seminfo *__buf;           // buffer for IPC_INFO
};

// Las estructuras y variables usadas para el semaforo y la shared memory que usan padre e hijos las hago globales porque a los hijos los creo con funciones
union semun semarg;
struct sembuf buf; 
int shmid,semid1,semid2;
// Estructura de la Shared Memory, con el bloque de memoria compartida y el tamaño de lo que el padre pudo leer
// Esto lo hago asi porque cuando el padre lea el ultimo bloque, tal vez leyo menos de 4096 y los hijos necesitan este tamaño
// para pasarselo a las funciones que hacen los efectos
typedef struct 
{
    size_t sizeLectura;              // cantidad de bytes leidos
    uint8_t buffer[BLOQUE_LECTURA];  // datos
} shm_block;

shm_block *shm_ptr;

pid_t pidEcho, pidDelay, pidFLP; // Variables para obtener pid de los hijos, globales para que el handler de SIGCHLD pueda usarlos
wav_header_t hdr; // header para el encabezado .wav, el padre lo lee del input.wav y lo guarda aca, 
                  // luego los hijos sera lo primero que escriban en el .wav de salida ya que debe mantener el mismo encabezado
int contChild=0;  // contador de procesos hijos

// Flags para indicar que algun child fallo y el padre debe relanzarlo, se usa en el handler de SIGCHLD si hubo una falla
volatile sig_atomic_t falloChildEcho = 0;
volatile sig_atomic_t falloChildDelay = 0;
volatile sig_atomic_t falloChildFLP = 0;

// Flags para indicar que un child termino, se setea en el handler de SIGTERM y luego los hijos terminaran si esta en 1
volatile sig_atomic_t finChildEcho = 0;
volatile sig_atomic_t finChildDelay = 0;
volatile sig_atomic_t finChildFLP = 0;

/*
*********************************************************************************************************
*                               PROTOTIPOS DE FUNCIONES Y HANDLERS
*********************************************************************************************************
*/
void handlerChild(int val);
void terminarEcho(int val);
void terminarDelay(int val);
void terminarFLP(int val);

void childEcho(void);
void childDelay(void);
void childFLP(void);

/*
*********************************************************************************************************
*                                         PROCESO PADRE
*********************************************************************************************************
*/

int main(void) // Aca empieza el Proceso Padre
{
   // Variables para manejo de shared memory y semaforos
   key_t semkey1, semkey2, shmkey; // Uso estos caracteres respectivamente: A, B, C

   /*********** APERTURA, CONFIGURACION E INICIALIZACION DE SEMAFORO 1 *********************
   **Lo usare para limitar el acceso a la Shared Memory
   ** Lo inicializo en 1, cuando el padre lo toma, lo pongo en 0 y asi ningun hijo puede leer en ese momento
   ** Al terminar de escribir lo suelta y hace +1, ahi los hijos podran acceder
   ** Cada hijo al leer lo toma y lo pone en 0, de esta forma solo un proceso hijo a la vez lee desde el buffer, evitando conflictos */
   if ((semkey1 = ftok("ej6.c", 'A')) == -1) // genero la key del semaforo 1 
   {
      perror("Error al generar token de Semaforo 1\n");// error al generar la key
      exit(1);
   }
   //se crea un semaforo
   //Cant. semaforos = 1
   //IPC_CREAT Crea el conjunto si todavía no existe
   //IPC_EXCL provoca un error si el conjunto ya existe.
   // 0666 Permisos de lectura y escritura para todos los usuarios
   if((semid1 = semget(semkey1, 1, IPC_CREAT | IPC_EXCL | 0666))==-1) // intento crear el sem1
   {
   	if(errno == EEXIST)  
   	{
   		if((semid1 = semget(semkey1,1,0))==-1)//ya estaba creado, entonces intento abrirlo
   		exit(1); //si no puedo error
   	}
   	else
   	{
   		exit(0);//otro error, salgo del programa
   	}
   }
   else
   {      
    printf("Semaforo de acceso a Shared Memory creado con exito!\n");     
   	semarg.val = 1;//inicializo en 1 el valor del semaforo
    //setea valores al semaforo (SETVAL)
   	if(semctl(semid1, 0, SETVAL, semarg)==-1) //int semctl (int semid, int semnum, int cmd, union semun arg)0
   	exit(1);
   }
   	
   /*********** APERTURA, CONFIGURACION E INICIALIZACION DE SEMAFORO 2 *********************
   ** Lo usare para indicar que hay datos nuevos listos para leer
   ** Lo inicializo en 0, cuando el padre termina de escribir, lo pone en +3, esto permite que cada hijo lea solo una vez por cada bloque
   ** y luego lo decrementa en 1 (cuando llegue a 0, ya ningun hijo podra tomarlo)
   ** El padre antes de volver a escribir en la shared memory se queda esperando a que este semaforo vuelva a 3 */
   if ((semkey2 = ftok("ej6.c", 'B')) == -1) // genero la key
   {
      perror("Error al generar token de semaforo 2\n");// error al generar la key
      exit(1);
   }
   if((semid2 = semget(semkey2, 1, IPC_CREAT | IPC_EXCL | 0666))==-1) //int semget(key_t key, int nsems, int semflg);//intento crear el sem
   {
   	if(errno == EEXIST)  
   	{
   		if((semid2 = semget(semkey2,1,0))==-1)//ya estaba creado, entonces intento abrirlo
   		exit(1); //si no puedo error
   	}
   	else
   	{
   		exit(0);//otro error, salgo del programa
   	}
   }
   else
   {       
      printf("Semaforo para indicar datos nuevos disponibles creado con exito!\n");       
      semarg.val = 0;//inicializo en 0 el valor del semaforo
   	  if(semctl(semid2, 0, SETVAL, semarg)==-1) //int semctl (int semid, int semnum, int cmd, union semun arg)0
   	  exit(1);
   }

   // ************ CONFIGURACION Y APERTURA DE SHARED MEMORY *********************
     
   if ((shmkey = ftok("ej6.c", 'C')) == -1) // genero la key
   {
      perror("Error al generar token de Shared Memory\n");// error al generar la key
      exit(1);
   }
   //Crear u obtener segmento de memoria compartida mediante IPC
   if ((shmid = shmget(shmkey, sizeof(shm_block), 0644 | IPC_CREAT)) == -1) // abro la shared memory
   {
      perror("Error al abrir Shared Memory"); // error al abrir la shared memory
      exit(1);
   }
   printf("Shared Memory creada con exito!\n");
   shm_ptr = shmat(shmid, (void *)0, 0); // Vincula la shared memory a un puntero a la estructura shm_block

   if (shm_ptr == (void *)(-1)) // verifico que el puntero sea valido
   {
      perror("Error al adjuntarse a la Shared Memory\n");// error al intentar adjuntarse
      exit(1);
   }

   // Abro archivo input.wav
   printf("Abriendo archivo input.wav ...\n");
   FILE *f_in = fopen("input.wav", "rb");
   if (!f_in) 
   {
      perror("Error abriendo archivo\n");
      return 1;
   }

   // IMPORTANTE ESTO ANTES DE CREAR A LOS HIJOS SINO HEREDAN LA ESTRUCTURA VACIA Y EL ARCHIVO .WAV QUEDA COMO EMPTY
   // Copio el encabezado del archivo .wav a la estructura hdr para que puedan luego escribirla los hijos al inicio del .wav de salida
   fread(&hdr, sizeof(hdr), 1, f_in); 
   // Confirmar que sea estéreo 8 bits
   if (hdr.num_channels != 2 || hdr.bits_per_sample != 8) {
      fprintf(stderr, "El WAV debe ser estéreo de 8 bits!\n");
      return 1;
   }

   // Linkeo señal SIGCHLD a handler para monitorear a los hijos y relanzarlos si algo salio mal y terminaron
   signal(SIGCHLD,handlerChild);

   // Antes de crear a los 3 hijos, tomo el semaforo 1 para que en la creacion de los hijos, todavia no puedan leer hasta que el padre no escriba en la shm
   buf.sem_num = 0; // Número de semáforo dentro del conjunto 
   buf.sem_op = -1; // Decrementar el semáforo 1 en 1
   buf.sem_flg = 0; // Sin opciones especiales
   /*
        semid1	Identificador del conjunto de semáforos.
        &buf	Dirección de la estructura que contiene la operación.
        1	    Cantidad de operaciones que se realizarán.
    */
   semop(semid1, &buf, 1);

   // Creo 3 procesos hijos, uno para cada efecto de audio
   childEcho();
   childDelay();
   childFLP();
   printf("3 procesos hijos creados con exito!\n");

   // Una vez creados los hijos, La primera vez leo el primer bloque y escribo en Shared Memory
   shm_ptr->sizeLectura = fread(shm_ptr->buffer, 1, BLOQUE_LECTURA, f_in);
   printf("Padre: leidos %zu bytes\n", shm_ptr->sizeLectura);
   fflush(stdout);

   // Libero por primera vez el semaforo 1 y pongo en 3 el semaforo 2 para que los hijos puedan procesar
   // Incremento en 3 el semaforo 2
   buf.sem_num = 0; 
   buf.sem_op = 3; // Cada hijo lo decrementa en 1, por lo tanto cuando los 3 hayan leido ya no podran tomarlo hasta que el padre lo reestablezca a 3
   buf.sem_flg = 0;
   semop(semid2, &buf, 1);

   // Libero el semaforo 1 (lo pone en 1) para que los hijos puedan acceder a la Shared Memory
   buf.sem_num = 0; 
   buf.sem_op = 1; 
   buf.sem_flg = 0;
   semop(semid1, &buf, 1);

   // Ahora el padre debe ir leyendo bloques de 4096 bytes de fin (input.wav) y escribiendolos en la Shared Memory
   do
   {
      // El padre debe volver a leer una vez que los 3 hijos hayan terminado, que es cuando el semaforo 2 vale 0
      while(semctl(semid2, 0, GETVAL, semarg)!=0)
         usleep(100); //duermo al proceso padre para que no quede consumiendo recursos
      // Una vez que los hijos terminaron, el padre toma el semaforo 1 
      buf.sem_num = 0; // 
      buf.sem_op = -1; // Decrementar el semáforo 1
      buf.sem_flg = 0;
      semop(semid1, &buf, 1);

      // Lee un bloque de 4096 bites de input.wav y lo escribe en la Shared Memory, apuntada por shm_ptr, la posicion en input.wav (f_in) se actualiza sola
      shm_ptr->sizeLectura = fread(shm_ptr->buffer, 1, BLOQUE_LECTURA, f_in);
      printf("Padre: leidos %zu bytes\n", shm_ptr->sizeLectura);
      fflush(stdout);

      // Incremento en 3 el semaforo 2, dandole 1 lectura de bloque a cada hijo
      buf.sem_num = 0; 
      buf.sem_op = 3; // Cada hijo lo decrementa en 1, por lo tanto cuando los 3 hayan leido ya no podran tomarlo hasta que el padre lo reestablezca a 3
      buf.sem_flg = 0;
      semop(semid2, &buf, 1);

      // Libero el semaforo 1 (lo pone en 1) para que los hijos puedan acceder a la Shared Memory
      buf.sem_num = 0; 
      buf.sem_op = 1; 
      buf.sem_flg = 0;
      semop(semid1, &buf, 1);
   } while (shm_ptr->sizeLectura > 0); // Lee hasta llegar al final del archivo

   printf("Padre: termine de leer input.wav\n");

   // Al terminar, el semaforo 2 quedo en 0, los hijos ya no pueden acceder a la shared memory y quedan esperando eternamente 
   // Por eso, el padre le avisa a los hijos que la lectura termino enviandoles una señal SIGTERM a cada uno
   kill(pidEcho, SIGTERM);
   kill(pidDelay, SIGTERM);
   kill(pidFLP, SIGTERM);

   // Remuevo semaforos y me desadjunto de la shared memory
   semctl(semid1, 0, IPC_RMID, NULL);
   semctl(semid2, 0, IPC_RMID, NULL);
   if (shmdt(shm_ptr) == -1) //desadjuntarse de shared memory
   {
      perror("Error al desadjuntarse de la shared memory\n"); // error al intentar desadjuntarme
      exit(1);
   }
   // Remuevo shared memory del sistema
   shmctl(shmid, IPC_RMID, NULL);
   // Cierro archivo de entrada
   fclose(f_in);

   // El padre espera a que todos los hijos mueran, childAlive se decrementa en el handler de SIGCHLD
   while (contChild>0) 
     sleep(5);
   printf("Padre: Proceso finalizado ...\n");
   // termino, regreso sin errores
   return 0;
}

/*
*********************************************************************************************************
*                                         PROCESOS HIJOS
*********************************************************************************************************
*/

void childEcho(void)
{
   pidEcho = fork();
   if(!pidEcho) // Lo que hace el proceso Echo es adentro de este if
   {
      uint8_t outbuf[BLOQUE_LECTURA]; // buffer adonde escribe la funcion de efecto de este hijo
      size_t totalWritten = 0;
      size_t written = 0;
      // Linkeo señal SIGTERM a handler de finalizacion de proceso
      signal(SIGTERM,terminarEcho);

      // Abre archivo de salida
      FILE *f_outEcho = fopen("echo.wav", "wb");
      if (!f_outEcho) 
      {
        perror("Child Echo: Error abriendo archivo de salida echo.wav\n");
        falloChildEcho = 1;
        exit(1);
      }
      if((fwrite(&hdr, sizeof(hdr), 1, f_outEcho))<1)  // copia encabezado del .wav en el archivo de salida
      {
        perror("Child Echo: Error copiando encabezado .wav\n");
        falloChildEcho = 1;
        exit(1);
      }

      // Pasa el delay en ms a delay en bytes para pasarselo a funcion eco
      int delay_frames = (hdr.sample_rate * ECHO_DELAY) / 1000;
      int delay_bytes  = delay_frames * 2; // 2 bytes por frame estéreo

      // Se queda en este loop leyendo de la Shared Memory, pasandole los 4096 bytes a la funcion de su efecto y escribiendo en el archivo de salida
      while(finChildEcho==0) // Solo sale del while si el padre envio la señal SIGTERM a childEcho y finChildEcho se pone en 1
      {
         // Primero se debe quedar esperando a que el semaforo 2 = 3, para que no vuelva a leer una vez que termino
         // De esta forma cada hijo lee de 1 bloque una sola vez, antes de pasar al siguiente bloque
         // Este es el primer hijo entonces el semaforo 2 tiene que ser 3 para salir del while
         while(semctl(semid2, 0, GETVAL, semarg)!=3)
         {
            usleep(100); //duermo al proceso para que no quede consumiendo recursos
            if(finChildEcho==1) // ESTE IF ES CLAVE PORQUE SINO SI UN HIJO TERMINA Y NO DECREMENTA SEM2 SE PUEDE QUEDAR ACA POR SIEMPRE POR MAS QUE EL PADRE LE MANDE LA SEÑAL DE FIN
               break;
         }

         // Intenta tomar semaforo 2 (hace -1), si puede es porque esta en 3 y hay datos listos, si esta en 0 el padre no termino y se bloquea
         buf.sem_num = 0; 
         buf.sem_op = -1; 
         buf.sem_flg = 0;
         semop(semid2, &buf, 1);

         // Si lo pudo tomar sigue aca, entonces toma el semaforo 1 y accede a la Shared Memory para que no pueda acceder el padre ni los otros hijos
         buf.sem_num = 0; 
         buf.sem_op = -1; 
         buf.sem_flg = 0;
         semop(semid1, &buf, 1);

         // Imprimir lo que el hijo ve
         printf("[ECHO] sizeLectura=%zu\n",shm_ptr->sizeLectura);
         fflush(stdout);

         // Le pasa lo que el padre escribio en la shared memory a la funcion eco, que escribe en outbuff y luego pasa esto al archivo de salida
         echo(shm_ptr->buffer, outbuf, shm_ptr->sizeLectura, ECHO_GAIN, delay_bytes);
         if((written = fwrite(outbuf, 1, shm_ptr->sizeLectura, f_outEcho))<shm_ptr->sizeLectura)
         {
            perror("Child Echo: Error escribiendo en archivo de salida echo.wav\n");
            falloChildEcho = 1;
            exit(1);
         }
         totalWritten += written;   // acumula la cantidad total escrita
         fflush(f_outEcho);

         // Suelta el semaforo 1
         buf.sem_num = 0; 
         buf.sem_op = 1; 
         buf.sem_flg = 0;
         semop(semid1, &buf, 1);
      }

      // Si el hijo debe terminar porque el padre termino y le avisa, sigue por aca, me desvinculo de la Shared Memory, cierro el archivo y termino
      if (shmdt(shm_ptr) == -1) //desadjuntarse de shared memory
      {
         perror("Child Echo: Error al desadjuntarse de la shared memory\n"); // error al intentar desadjuntarme
         exit(1);
      }
      printf("[ECHO] sizeof(hdr) = %zu\n", sizeof(hdr));
      printf("[ECHO]: totalWritten = %zu\n", totalWritten); // <-- ¡AÑADIR ESTO!
      printf("[ECHO]: totalWritten (Hex) = %X\n", (unsigned int)totalWritten); // <-- Y esto
      printf("[ECHO]: Riff Size Calculado = %u\n", totalWritten + 36);

      // Esta parte es para reescribir el encabezado del archivo .wav
      hdr.data_size = totalWritten;
      hdr.riff_size = totalWritten + 36;  // 36 = tamaño del header WAV sin "RIFF" + 8 bytes
      // Mover al inicio del archivo
      if (fseek(f_outEcho, 0, SEEK_SET) != 0) {
          perror("[ECHO]: Error al hacer fseek a 0");
          exit(1);
      }
      printf("[ECHO]: Puntero movido a inicio.\n");
      // Reescribir el encabezado de 44 bytes
      if (fwrite(&hdr, sizeof(hdr), 1, f_outEcho) < 1) {
          perror("[ECHO]: Error reescribiendo encabezado final");
          exit(1);
      }
      printf("[ECHO]: Encabezado reescrito.\n");
      // Asegurar que el encabezado se haya escrito en disco
      if (fflush(f_outEcho) != 0) {
          perror("[ECHO]: Error en fflush final");
          exit(1);
      }
      fclose(f_outEcho);
      printf("Child Echo: Escritura finalizada ... fin de proceso\n");
      exit(0);
   }
   else // El padre va al else y aumentar contChild
   {
      contChild++;
   }
}

void childDelay(void)
{
   pidDelay = fork();
   if(!pidDelay) // Lo que hace el proceso Delay es adentro de este if
   {
      uint8_t outbuf[BLOQUE_LECTURA]; // buffer adonde escribe la funcion de efecto de este hijo
      size_t totalWritten = 0;
      size_t written = 0;
      // Linkeo señal SIGTERM a handler de finalizacion de proceso
      signal(SIGTERM,terminarDelay);

      // Abre archivo de salida
      FILE *f_outDelay = fopen("delay.wav", "wb");
      if (!f_outDelay) 
      {
        perror("Child Delay: Error abriendo archivo de salida delay.wav\n");
        falloChildDelay = 1;
        exit(1);
      }
      if((fwrite(&hdr, sizeof(hdr), 1, f_outDelay))<1)  // copia encabezado del .wav en el archivo de salida
      {
        perror("Child Delay: Error copiando encabezado .wav\n");
        falloChildDelay = 1;
        exit(1);
      }

      // Pasa el delay en ms a delay en bytes para pasarselo a funcion eco
      int delay_bytes = (int)(DELAY_SECONDS * hdr.sample_rate * hdr.num_channels);

      // Se queda en este loop leyendo de la Shared Memory, pasandole los 4096 bytes a la funcion de su efecto y escribiendo en el archivo de salida
      while(finChildDelay==0) // Solo sale del while si el padre envio la señal SIGTERM a childDelay y finChildDelay se pone en 1
      {
         // Primero se debe quedar esperando a que el semaforo 2 = 2, para que no vuelva a leer una vez que termino
         // De esta forma cada hijo lee de 1 bloque una sola vez, antes de pasar al siguiente bloque
         // Este es el segundo hijo entonces el semaforo 2 tiene que ser 2 para salir del while
         while(semctl(semid2, 0, GETVAL, semarg)!=2)
         {
            usleep(100); //duermo al proceso para que no quede consumiendo recursos
            if(finChildDelay==1) // ESTE IF ES CLAVE PORQUE SINO SI UN HIJO TERMINA Y NO DECREMENTA SEM2 SE PUEDE QUEDAR ACA POR SIEMPRE POR MAS QUE EL PADRE LE MANDE LA SEÑAL DE FIN
               break;
         }

         // Intenta tomar semaforo 2 (hace -1), si puede es porque esta en 2 y hay datos listos, si esta en 0 el padre no termino y se bloquea
         buf.sem_num = 0; 
         buf.sem_op = -1; 
         buf.sem_flg = 0;
         semop(semid2, &buf, 1);

         // Si lo pudo tomar sigue aca, entonces toma el semaforo 1 y accede a la Shared Memory para que no pueda acceder el padre ni los otros hijos
         buf.sem_num = 0; 
         buf.sem_op = -1; 
         buf.sem_flg = 0;
         semop(semid1, &buf, 1);

         // Imprimir lo que el hijo ve
         printf("[DELAY] sizeLectura=%zu\n",shm_ptr->sizeLectura);
         fflush(stdout);

         // Le pasa lo que el padre escribio en la shared memory a la funcion delay, que escribe en outbuff y luego pasa esto al archivo de salida
         delay(shm_ptr->buffer, outbuf, shm_ptr->sizeLectura, delay_bytes);
         if((written = fwrite(outbuf, 1, shm_ptr->sizeLectura, f_outDelay))<shm_ptr->sizeLectura)
         {
            perror("Child Echo: Error escribiendo en archivo de salida delay.wav\n");
            falloChildDelay = 1;
            exit(1);
         }
         totalWritten += written;   // acumula la cantidad total escrita
         fflush(f_outDelay);
         // Suelta el semaforo 1
         buf.sem_num = 0; 
         buf.sem_op = 1; 
         buf.sem_flg = 0;
         semop(semid1, &buf, 1);
      }
      // Si el hijo debe terminar porque el padre termino y le avisa, sigue por aca, me desvinculo de la Shared Memory, cierro el archivo y termino
      if (shmdt(shm_ptr) == -1) //desadjuntarse de shared memory
      {
         perror("Child Echo: Error al desadjuntarse de la shared memory\n"); // error al intentar desadjuntarme
         exit(1);
      }
      printf("[DELAY] sizeof(hdr) = %zu\n", sizeof(hdr));
      printf("[DELAY]: totalWritten = %zu\n", totalWritten); // <-- ¡AÑADIR ESTO!
      printf("[DELAY]: totalWritten (Hex) = %X\n", (unsigned int)totalWritten); // <-- Y esto
      printf("[DELAY]: Riff Size Calculado = %u\n", totalWritten + 36);

      // Esta parte es para reescribir el encabezado del archivo .wav
      hdr.data_size = totalWritten;
      hdr.riff_size = totalWritten + 36;  // 36 = tamaño del header WAV sin "RIFF" + 8 bytes
      // Mover al inicio del archivo
      if (fseek(f_outDelay, 0, SEEK_SET) != 0) {
          perror("[DELAY]: Error al hacer fseek a 0");
          exit(1);
      }
      printf("[DELAY]: Puntero movido a inicio.\n");
      // Reescribir el encabezado de 44 bytes
      if (fwrite(&hdr, sizeof(hdr), 1, f_outDelay) < 1) {
          perror("[DELAY]]: Error reescribiendo encabezado final");
          exit(1);
      }
      printf("[DELAY]: Encabezado reescrito.\n");
      // Asegurar que el encabezado se haya escrito en disco
      if (fflush(f_outDelay) != 0) {
          perror("[DELAY]: Error en fflush final");
          exit(1);
      }
      fclose(f_outDelay);
      printf("Child Delay: Escritura finalizada ... fin de proceso\n");
      exit(0);
   }
   else // El padre va al else y aumentar contChild
   {
      contChild++;
   }
}

void childFLP(void)
{
   pidFLP = fork();
   if(!pidFLP) // Lo que hace el proceso FLP es adentro de este if
   {
      uint8_t outbuf[BLOQUE_LECTURA]; // buffer adonde escribe la funcion de efecto de este hijo
      size_t totalWritten = 0;
      size_t written = 0;
      // Linkeo señal SIGTERM a handler de finalizacion de proceso
      signal(SIGTERM,terminarFLP);

      // Abre archivo de salida
      FILE *f_outFLP = fopen("fir_low_pass.wav", "wb");
      if (!f_outFLP) 
      {
        perror("Child FLP: Error abriendo archivo de salida fir_low_pass.wav\n");
        falloChildFLP = 1;
        exit(1);
      }
      if((fwrite(&hdr, sizeof(hdr), 1, f_outFLP))<1)  // copia encabezado del .wav en el archivo de salida
      {
        perror("Child FLP: Error copiando encabezado .wav\n");
        falloChildFLP = 1;
        exit(1);
      }

      // Se queda en este loop leyendo de la Shared Memory, pasandole los 4096 bytes a la funcion de su efecto y escribiendo en el archivo de salida
      while(finChildFLP==0) // Solo sale del while si el padre envio la señal SIGTERM a childFLP y finChildFLP se pone en 1
      {
         // Primero se debe quedar esperando a que el semaforo 2 = 1, para que no vuelva a leer una vez que termino
         // De esta forma cada hijo lee de 1 bloque una sola vez, antes de pasar al siguiente bloque
         // Este es el tercer hijo entonces el semaforo 2 tiene que ser 1 para salir del while
         while(semctl(semid2, 0, GETVAL, semarg)!=1)
         {
            usleep(100); //duermo al proceso para que no quede consumiendo recursos
            if(finChildFLP==1) // ESTE IF ES CLAVE PORQUE SINO SI UN HIJO TERMINA Y NO DECREMENTA SEM2 SE PUEDE QUEDAR ACA POR SIEMPRE POR MAS QUE EL PADRE LE MANDE LA SEÑAL DE FIN
               break;
         }

         // Intenta tomar semaforo 2 (hace -1), si puede es porque esta en 1 y hay datos listos, si esta en 0 el padre no termino y se bloquea
         buf.sem_num = 0; 
         buf.sem_op = -1; 
         buf.sem_flg = 0;
         semop(semid2, &buf, 1);

         // Si lo pudo tomar sigue aca, entonces toma el semaforo 1 y accede a la Shared Memory para que no pueda acceder el padre ni los otros hijos
         buf.sem_num = 0; 
         buf.sem_op = -1; 
         buf.sem_flg = 0;
         semop(semid1, &buf, 1);

         // Imprimir lo que el hijo ve
         printf("[LPF] sizeLectura=%zu\n",shm_ptr->sizeLectura);
         fflush(stdout);

         // Le pasa lo que el padre escribio en la shared memory a la funcion FLP, que escribe en outbuff y luego pasa esto al archivo de salida
         fir_low_pass(shm_ptr->buffer, outbuf, shm_ptr->sizeLectura, h);
         if((written = fwrite(outbuf, 1, shm_ptr->sizeLectura, f_outFLP))<shm_ptr->sizeLectura)
         {
            perror("Child FLP: Error escribiendo en archivo de salida fir_low_pass.wav\n");
            falloChildFLP = 1;
            exit(1);
         }
         totalWritten += written;   // acumula la cantidad total escrita
         fflush(f_outFLP);
         // Suelta el semaforo 1
         buf.sem_num = 0; 
         buf.sem_op = 1; 
         buf.sem_flg = 0;
         semop(semid1, &buf, 1);
      }

      // Si el hijo debe terminar porque el padre termino y le avisa, sigue por aca, me desvinculo de la Shared Memory, cierro el archivo y termino
      if (shmdt(shm_ptr) == -1) //desadjuntarse de shared memory
      {
         perror("Child FLP: Error al desadjuntarse de la shared memory\n"); // error al intentar desadjuntarme
         exit(1);
      }
      printf("[LPF] sizeof(hdr) = %zu\n", sizeof(hdr));
      printf("[LPF]: totalWritten = %zu\n", totalWritten); // <-- ¡AÑADIR ESTO!
      printf("[LPF]: totalWritten (Hex) = %X\n", (unsigned int)totalWritten); // <-- Y esto
      printf("[LPF]: Riff Size Calculado = %u\n", totalWritten + 36);

      // Esta parte es para reescribir el encabezado del archivo .wav
      hdr.data_size = totalWritten;
      hdr.riff_size = totalWritten + 36;  // 36 = tamaño del header WAV sin "RIFF" + 8 bytes
      // Mover al inicio del archivo
      if (fseek(f_outFLP, 0, SEEK_SET) != 0) {
          perror("[LPF]: Error al hacer fseek a 0");
          exit(1);
      }
      printf("[LPF]: Puntero movido a inicio.\n");
      // Reescribir el encabezado de 44 bytes
      if (fwrite(&hdr, sizeof(hdr), 1, f_outFLP) < 1) {
          perror("[LPF]: Error reescribiendo encabezado final");
          exit(1);
      }
      printf("[LPF]: Encabezado reescrito.\n");
      // Asegurar que el encabezado se haya escrito en disco
      if (fflush(f_outFLP) != 0) {
          perror("[LPF]: Error en fflush final");
          exit(1);
      }
      fclose(f_outFLP);
      printf("Child FLP: Escritura finalizada ... fin de proceso\n");
      exit(0);
   }
   else // El padre va al else y aumentar contChild
   {
      contChild++;
   }
}

/*
*********************************************************************************************************
*                                 HANDLERS ASOCIADOS A SEÑALES
*********************************************************************************************************
*/

/* 
*************************************************************************
*  Handler que atiende el padre cuando los hijos mueren y envian SIGCHLD
*************************************************************************
*  Si falloChild == 1 es porque algo fallo durante el proceso y el padre los relanza
*  Si no, es porque realmente terminaron y solo decrementa contChild */

void handlerChild(int val)
{
   pid_t PID = wait(NULL);

   if (PID == pidEcho) 
   {
      if (falloChildEcho) 
      {
         falloChildEcho = 0;
         printf("Relanzando Echo...\n");
         childEcho();
      } 
      else 
         contChild--;
   } 
   else if (PID == pidDelay) 
   {
      if (falloChildDelay) 
      {
         falloChildDelay = 0;
         printf("Relanzando Delay...\n");
         childDelay();
      } 
      else 
         contChild--;
   } 
   else if (PID == pidFLP) 
   {
      if (falloChildFLP) 
      {
         falloChildFLP = 0;
         printf("Relanzando FIR LP...\n");
         childFLP();
      } 
      else 
      contChild--;
   }
}

/* 
***********************************************************************************
* Handler que atienden los hijos cuando el padre les avisa que termino con SIGTERM
***********************************************************************************
* Cada hijo de desadjunta de la Shared Memory, cierra el archivo de salida y finaliza, esto envia SIGCHLD al padre */

void terminarEcho(int val) 
{
   finChildEcho = 1;
}

void terminarDelay(int val) 
{
   finChildDelay = 1;
}

void terminarFLP(int val) 
{
   finChildFLP = 1;
}
