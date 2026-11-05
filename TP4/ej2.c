/* Ejercicio 4 - 2
*****************************************************************************************************************************
Escriba un proceso que maneje las siguientes señales por medio de handlers propios:
SIGUSR1: Cada vez que la recibe crea una instancia child. La instancia child presenta por stdout el siguiente mensaje “Soy el proceso N°: ”, 
y luego de 60 segundos finaliza su ejecución. No se deben crear más de n childs, en donde n es el primer argumento recibido por línea de comandos.
SIGINT: El proceso no debe aceptar ser interrumpido desde el teclado mediante CTRL-C
SIGCHLD: Evitar la generación de programas zombies.
*****************************************************************************************************************************
*/

/*
*********************************************************************************************************
*                          	Headers
*********************************************************************************************************
*/

#include <stdio.h>
#include <signal.h>
#include <sys/types.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <sys/types.h>
#include <sys/ipc.h>
#include <sys/msg.h>
#include <sys/wait.h>

/*
*********************************************************************************************************
*                          Prototipos de funcion
*********************************************************************************************************
*/

void handlerSigUsr1(int val);
void handlerSigChld(int val);
void handlerSigInt(int val);
void handlerSigQuit(int val);

/*
*********************************************************************************************************
*                          Variables globales
*********************************************************************************************************
*/

//flag para mantener al hijo vivo mientras 
char childAlive=0, crearHijo=0;
char maxChilds=0;

/*
*********************************************************************************************************
*                               main()
*********************************************************************************************************
*/

int main(int argc, char** argv)
{
  char tecla = 'A';
  int pid;
  
         //Verifico cantidad de parametros
    if(argc != 2)
    {
      //cantidad invalida de parametros
      printf("Cantidad invalida de parametros\n");
      exit(1);
    }
    maxChilds=atoi(argv[1]);
    
	pid=getpid();
	printf("Padre: tengo PID %d.\n", pid);
	printf("Esperando señales...");
	
	// cargo handler
	signal(SIGUSR1, handlerSigUsr1);
	signal(SIGINT, handlerSigInt);
	signal(SIGQUIT, handlerSigQuit);
	signal(SIGCHLD, handlerSigChld);
		
	while(1)
	{
    if (childAlive == maxChilds) 
    {
      printf("Padre: se alcanzó el máximo de hijos (%d). No creo más y salgo.\n", maxChilds);
      break; // salgo del while(1)
		}
	  if(crearHijo)
	  {
	    crearHijo = 0;
	    // creo proceso hijo
	    if(!fork())
	    {//Proceso Hijo
	      pid=getpid();
	      
	      //imprimir texto y esperar
	      printf("Soy el proceso N°: %d.\n", childAlive);
	      // duermo el proceso durante 60 segundos
	      sleep(10);
	      exit(0);
	    }
	    else
	    {
	    	childAlive++;
	    }	 
	  }
	}
	
	while (childAlive>0) {
	  printf("Padre: Quedan %d procesos. Esperando que mueran procesos hijos...\n",childAlive);
	  sleep(5);
	}
	printf("Padre: salgo del proceso\n");
	// termino, regreso sin errores
	return 0;
}

/*
*********************************************************************************************************
*                                             handlerSigUsr1()
*********************************************************************************************************
*/

//Entra al handler al hacer kill -USR1 "PID"
void handlerSigUsr1(int val)
{  
	// espero la señal SIGCHLD de cualquier hijo
	if(childAlive <= maxChilds){
	  //creo un hijo
	  crearHijo=1;
	  printf("recibi la señal\n");
	}
	else
	{
	  printf("Ya existen %d procesos. \n",maxChilds);
	}
}

/*
*********************************************************************************************************
*                                             handlerSigChld()
*********************************************************************************************************
*/

void handlerSigChld(int val)
{  
	// espero la señal SIGCHLD de cualquier hijo
	wait(0);
	// decremento cantidad de hijos
	childAlive --;
	printf("quedan %d hijos. \n",childAlive);
	return;
}

/*
*********************************************************************************************************
*                                             handlerSigInt()
*********************************************************************************************************
*/

void handlerSigInt(int val)
{  
    printf("Tu Ctr+C no tiene poder aqui. \n");
    return;
}

/*
*********************************************************************************************************
*                                             handlerSigQuit()
*********************************************************************************************************
*/

void handlerSigQuit(int val)
{  
  printf("Tu Ctr+C no tiene poder aqui. \n");
  return;
}