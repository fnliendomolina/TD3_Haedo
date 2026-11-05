/* Ejercicio 4 - 3
*****************************************************************************************************************************
Modifique el programa del Ejercicio 4.2, para que cada proceso child presente la siguiente información en pantalla cada 10 segundos.
“Soy el proceso xxxx. Mi padre es el proceso yyyy. Mi GroupId es zzzz. Mi copia de la variable Nchilds vale nn”. 
(NChilds es la variable en la que se cuentan los procesos hijos creados mediante SIGUSR1.
Todos los procesos finalizan únicamente con SIGKILL. No incluyen el tiempo de expiración solicitado en el Ejercicio 4.2.
Para ello se pueden utilizar las funciones getpid(), getppid() y getgid().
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
	
	// cargo handler
	signal(SIGUSR1, handlerSigUsr1);
	signal(SIGINT, handlerSigInt);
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
	    {
          //Proceso Hijo
	      int pidPadre, pidChild, groupID;
	      pidPadre=getppid();
	      pidChild=getpid();
	      groupID=getgid();
	      while(1)
	      {
		    //imprimir texto cada 10s y esperar
			printf("Soy el proceso %d. Mi padre es %d. Mi GroupId es %d. NChilds=%d\n", pidChild, pidPadre, groupID, childAlive);
			// duermo el proceso durante 60 segundos
		    sleep(10);
	      }
	    }
	    else
	    {   //Proceso padre creando un hijo mas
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

