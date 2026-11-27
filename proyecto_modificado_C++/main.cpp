// ===========================================================================
// SIMULADOR DE ECOSISTEMA
//
// Tres especies (A, B y C) compiten en un tablero. Cada una tiene su propio
// caracter (A ataca, B se defiende, C es pacifista y dificil de atrapar), todas
// envejecen, evolucionan con el tiempo y sufren desastres naturales. Gana la
// ultima especie en pie. La simulacion avanza sola y se controla con el teclado.
//
// Estructura del archivo:
//   1. Constantes del juego
//   2. Colores
//   3. Clase Mundo (el motor de la simulacion)
//   4. Terminal (teclas sin Enter, pausas, pintar pantallas)
//   5. Lectura de datos y partidas guardadas
//   6. Pantallas (inicio, editor, desastres, resultado, simulacion)
//   7. main
// ===========================================================================
#include <iostream>
#include <algorithm>  // min, max y count
#include <cstdlib>   // rand, srand, exit
#include <cstdio>    // setvbuf
#include <ctime>     // time (semilla del azar)
#include <limits>    // limpiar el buffer de cin en lecturas invalidas
#include <string>    // prompts, nombres de partida y avisos
#include <fstream>   // guardar y cargar partidas en archivos
#include <sstream>   // armar los cuadros de pantalla y los avisos de evolucion

// Partes que dependen del sistema: pausas, leer teclas sin Enter y activar los colores
// en la consola de Windows.
#ifdef _WIN32
  #define NOMINMAX             // evita que windows.h rompa numeric_limits<...>::max()
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>         // Sleep y modo de consola
  #include <conio.h>           // _kbhit / _getch: leer teclas sin esperar Enter
  #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
    #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
  #endif
#else
  #include <unistd.h>          // read, isatty
  #include <termios.h>         // modo "crudo" de la terminal (teclas sin Enter)
  #include <sys/select.h>      // saber si hay una tecla esperando
  #include <sys/ioctl.h>       // tamano visible de la terminal
#endif

using namespace std;                 // Para escribir cout en vez de std::cout

// ===========================================================================
// 1. Constantes del juego
// ===========================================================================

// --- Tablero y especies ---
const int MIN_TAM          = 3;      // Tamano minimo del tablero (filas y columnas)
const int MAX_TAM          = 20;     // Tamano maximo del tablero
const int NUM_ESPECIES     = 3;      // Especies A, B y C (se numeran 1, 2 y 3)
const int NUM_GENES        = 3;      // Genes por especie: resistencia, fertilidad y fuerza/camuflaje
const int EDAD_ADULTA      = 4;      // A partir de esta edad el individuo se ve en MAYUSCULA
const int TURNOS_EVOLUCION = 20;     // Cada cuantos turnos vivos una especie evoluciona
const int MAX_NIVEL        = 5;      // Nivel maximo de cada gen

// --- Partidas guardadas ---
const int MAX_RANURAS      = 5;      // Cantidad de partidas que se pueden guardar
const int MAX_NOMBRE       = 31;     // Largo maximo del nombre de una partida
const char * const CABECERA = "ECOSISTEMA 1";   // Primera linea de un archivo de partida

// --- Balance del combate. Se cambian aqui y afectan a toda la simulacion. ---
const int PROB_ATAQUE_A    = 100;    // % de turnos en que A ataca si tiene un enemigo al lado
const int VICTORIA_A_VS_B  = 66;     // % base de que A gane cuando ataca a B (B se defiende)
const int CAPTURA_A_VS_C   = 100;    // % base de que A atrape a C cuando la ataca (si falla, C escapa)
const int CAPTURA_MINIMA   = 40;     // La captura de C nunca baja de este %, por mas camuflaje que tenga
const int CAMUFLAJE_NIVEL  = 6;      // Cada nivel de camuflaje de C baja la captura en este %
const int FUERZA_NIVEL     = 5;      // Cada nivel de fuerza sube (o baja, si es del rival) el % de victoria
const int MUERTE_A         = 7;      // % de morir de forma natural por turno (A: la mas mortal)
const int MUERTE_B         = 4;      //                                        (B: normal)
const int MUERTE_C         = 3;      //                                        (C: la que mas vive)
const int FERTIL_A         = 18;     // % de reproducirse por turno si hay pareja y hueco (A: normal)
const int FERTIL_B         = 18;     //                                                   (B: normal)
const int FERTIL_C         = 19;     //                                                   (C: la mas fertil)
const int FERTIL_NIVEL     = 3;      // Cada nivel de fertilidad suma este % de natalidad
const int FERTIL_MAXIMA    = 90;     // La natalidad nunca pasa de este %

// --- Bendicion divina ---
const int BENDICION_TURNOS = 10;     // Duracion de la bendicion
const int BENDICION_BONUS  = 10;     // % extra de natalidad mientras dura

// --- Contenidos especiales de una celda (ademas de 0 = vacio y 1/2/3 = especies) ---
const int ABISMO = 4;                // Grieta abierta por un terremoto: nada vive ni nace aqui
const int FUEGO  = 5;                // Fuego encendido: quema a los vecinos y se apaga solo

// --- Desastres naturales ---
const int FUEGO_DURACION     = 2;    // Turnos que dura una celda ardiendo
const int FUEGO_PROPAGACION  = 60;   // % de que el fuego salte a cada vecino con individuo, por turno
const int EPIDEMIA_LETALIDAD = 40;   // % de la especie mas numerosa que muere en una epidemia
const int PLAGA_LETALIDAD    = 30;   // % de individuos (de cualquier especie) que mueren en una plaga
const int AUTO_OCASIONAL     = 2;    // % de probabilidad por turno de un desastre al azar (ocasionales)
const int AUTO_FRECUENTE     = 6;    // % de probabilidad por turno de un desastre al azar (frecuentes)

// --- Velocidades de la simulacion: milisegundos que dura cada turno en cada nivel (1 = la mas lenta) ---
const int NIVELES_VEL = 8;
const int MS_NIVEL[ NIVELES_VEL ] = { 1000, 700, 500, 350, 200, 120, 60, 30 };
const int NIVEL_INICIAL = 4;

// Los 8 vecinos de una celda, en este orden (arriba-izquierda ... abajo-derecha)
const int VECINO_DI[ 8 ] = { -1, -1, -1,  0, 0,  1, 1, 1 };
const int VECINO_DJ[ 8 ] = { -1,  0,  1, -1, 1, -1, 0, 1 };

// true si el contenido de una celda es un individuo (especie 1, 2 o 3)
static bool esIndividuo( int valor )
{
  return valor >= 1 && valor <= NUM_ESPECIES;
}

// ===========================================================================
// 2. Colores (codigos ANSI). Si la consola no los soporta, ansiActivo queda en false
//    y todo se imprime en blanco y negro.
// ===========================================================================
static bool ansiActivo = false;

// Color de un individuo: A verde, B rojo, C cian. Los adultos van en negrita (mas brillantes)
// y las celdas vacias en gris.
static const char * colorDe( int especie, bool adulto )
{
  if( !ansiActivo )
    return "";
  if( especie == 0 )
    return "\033[90m";
  if( especie == ABISMO )
    return "\033[33m";                           // Grieta: marron
  if( especie == FUEGO )
    return "\033[1;93m";                         // Fuego: amarillo brillante
  if( especie == 1 )
    return adulto ? "\033[1;32m" : "\033[32m";
  if( especie == 2 )
    return adulto ? "\033[1;31m" : "\033[31m";
  return adulto ? "\033[1;36m" : "\033[36m";
}

static const char * colorReset( )
{
  return ansiActivo ? "\033[0m" : "";
}

// ===========================================================================
// 3. Clase Mundo: el tablero y todas las reglas de la simulacion
// ===========================================================================
class Mundo
{
  private:
    int filas;                       // Numero de filas del tablero
    int columnas;                    // Numero de columnas del tablero
    int * celdas;                    // Arreglo dinamico: 0 = vacio, 1/2/3 = especie, ABISMO, FUEGO
    int * edad;                      // Edad de cada individuo (turnos vivos; en el fuego, lo que lleva ardiendo)
    int turno;                       // Turnos simulados hasta ahora
    int bendicion;                   // Turnos que le quedan a la bendicion (0 = sin bendicion)
    int turnosVivos[ NUM_ESPECIES + 1 ];            // Turnos seguidos que lleva viva cada especie (1..3)
    int genes[ NUM_ESPECIES + 1 ][ NUM_GENES ];     // [0] resistencia, [1] fertilidad, [2] fuerza (camuflaje en C)

    // Espacio de trabajo de avanzarTurno. Se pide una sola vez y se reutiliza en todos los
    // turnos (antes se pedia y devolvia memoria al heap en cada turno).
    int * celdasSig;                 // El mundo del turno siguiente, que se va armando
    int * edadSig;                   // Las edades del turno siguiente
    int * orden;                     // Orden (barajado) en que se procesan las celdas

    // Un Mundo posee memoria dinamica, asi que no se puede copiar (se declara y no se define).
    Mundo( const Mundo & );
    Mundo & operator=( const Mundo & );

    // Nombre de cada gen (para los avisos de evolucion). El tercer gen de C es "camuflaje":
    // asi C evoluciona a la par de B y no le gana solo por tener mas mejoras utiles.
    static const char * nombreGen( int especie, int g )
    {
      if( g == 0 )      return "resistencia (muere menos)";
      else if( g == 1 ) return "fertilidad (se reproduce mas)";
      else if( especie == 3 ) return "camuflaje (es mas dificil de atrapar)";
      else              return "fuerza (gana mas combates)";
    }

    // Sube un nivel de un gen al azar de la especie. Devuelve el aviso (o "" si ya
    // tiene todos los genes al maximo).
    string mutar( int especie )
    {
      int candidatos[ NUM_GENES ];
      int n = 0;
      for( int g = 0; g < NUM_GENES; g++ )
      {
        if( genes[ especie ][ g ] < MAX_NIVEL )
          candidatos[ n++ ] = g;
      }
      if( n == 0 )
        return "";
      int g = candidatos[ rand( ) % n ];
      genes[ especie ][ g ]++;
      ostringstream aviso;
      aviso << "  >> [Turno " << turno << "] La especie " << (char)( 'A' + especie - 1 )
            << " evoluciono: " << nombreGen( especie, g )
            << " (nivel " << genes[ especie ][ g ] << ")" << endl;
      return aviso.str( );
    }

    // Indice en los arreglos del vecino numero d (0..7) de la celda (i, j), o -1 si cae
    // fuera del tablero.
    int vecino( int i, int j, int d ) const
    {
      int ni = i + VECINO_DI[ d ];
      int nj = j + VECINO_DJ[ d ];
      if( ni < 0 || nj < 0 || ni >= filas || nj >= columnas )
        return -1;
      return ni * columnas + nj;
    }

    // --- Las fases de avanzarTurno (el orden de las llamadas a rand( ) no se debe tocar) ---

    // Fuego: cada celda ardiendo puede encender a los vecinos que tengan un individuo (los
    // quema) y se apaga despues de FUEGO_DURACION turnos. Las celdas que se encienden en este
    // turno empiezan a propagar recien en el siguiente.
    void propagarFuego( )
    {
      int total = filas * columnas;
      for( int k = 0; k < total; k++ )
      {
        if( celdas[ k ] != FUEGO )
          continue;
        int fi = k / columnas;
        int fj = k % columnas;
        for( int d = 0; d < 8; d++ )
        {
          int nidx = vecino( fi, fj, d );
          if( nidx < 0 )
            continue;
          if( esIndividuo( celdas[ nidx ] ) && celdasSig[ nidx ] == celdas[ nidx ]
              && rand( ) % 100 < FUEGO_PROPAGACION )
          {
            celdasSig[ nidx ] = FUEGO;            // El individuo se quema y la celda arde
            edadSig[ nidx ] = 0;
          }
        }
        edadSig[ k ]++;
        if( edadSig[ k ] >= FUEGO_DURACION )
        {
          celdasSig[ k ] = 0;                     // El fuego se apaga: queda vacia
          edadSig[ k ] = 0;
        }
      }
    }

    // Las celdas se procesan en ORDEN AL AZAR (se baraja cada turno). Si se recorrieran siempre
    // de arriba-izquierda a abajo-derecha, se favoreceria sistematicamente a quien empieza
    // en las ultimas celdas, sin importar la especie.
    void barajarOrden( )
    {
      int total = filas * columnas;
      for( int k = 0; k < total; k++ )
        orden[ k ] = k;
      for( int k = total - 1; k > 0; k-- )        // Barajar (Fisher-Yates)
      {
        int r = rand( ) % ( k + 1 );
        int tmp = orden[ k ];
        orden[ k ] = orden[ r ];
        orden[ r ] = tmp;
      }
    }

    // Combate de la celda idx (fila i, columna j): solo A ataca; B se defiende y C es pacifista.
    // peleo pasa a true si A ataco (atacar cuesta: ese turno no se reproduce).
    // Devuelve false si el atacante murio en el combate.
    bool combatir( int idx, int i, int j, int especie, bool & peleo )
    {
      if( especie != 1 || rand( ) % 100 >= PROB_ATAQUE_A )
        return true;
      int enemigo[ 8 ];                           // Indices de los enemigos vecinos
      int enemigos = 0;
      for( int d = 0; d < 8; d++ )
      {
        int nidx = vecino( i, j, d );
        // Enemigo = otra especie que sigue viva en la copia
        if( nidx >= 0 && esIndividuo( celdas[ nidx ] ) && celdas[ nidx ] != especie
            && celdasSig[ nidx ] == celdas[ nidx ] )
          enemigo[ enemigos++ ] = nidx;
      }
      if( enemigos == 0 )
        return true;
      int eidx = enemigo[ rand( ) % enemigos ];   // Escoge un enemigo al azar
      peleo = true;
      if( rand( ) % 100 < probVictoria( especie, celdas[ eidx ] ) )
      {
        celdasSig[ eidx ] = 0;                    // Gana A: muere el rival
        edadSig[ eidx ] = 0;
      }
      else if( celdas[ eidx ] != 3 )
      {
        celdasSig[ idx ] = 0;                     // Gana B (se defendio): muere A
        edadSig[ idx ] = 0;
        return false;
      }
      // Si el rival era C y escapo: C es pacifista, no le hace nada a A
      return true;
    }

    // Reproduccion de la celda (i, j): necesita un vecino de su especie y un hueco libre.
    void reproducir( int i, int j, int especie )
    {
      if( contarVecinos( i, j, especie ) == 0 || rand( ) % 100 >= probReproduccion( especie ) )
        return;
      int libre[ 8 ];                             // Indices de los huecos libres en la copia
      int libres = 0;
      for( int d = 0; d < 8; d++ )
      {
        int nidx = vecino( i, j, d );
        if( nidx >= 0 && celdasSig[ nidx ] == 0 )
          libre[ libres++ ] = nidx;
      }
      if( libres == 0 )                           // Si no hay donde poner al hijo, no nace
        return;
      int cidx = libre[ rand( ) % libres ];       // Escoge un hueco al azar
      celdasSig[ cidx ] = especie;                // Nace el hijo
      edadSig[ cidx ] = 0;
    }

    // Evolucion: cada TURNOS_EVOLUCION turnos viva, la especie mejora un gen.
    // Devuelve los avisos de ese turno.
    string evolucionar( )
    {
      string aviso = "";
      for( int e = 1; e <= NUM_ESPECIES; e++ )
      {
        if( contarEspecie( e ) > 0 )
          turnosVivos[ e ]++;
        else
          turnosVivos[ e ] = 0;                   // Si se extingue, empieza de cero
        if( turnosVivos[ e ] > 0 && turnosVivos[ e ] % TURNOS_EVOLUCION == 0 )
          aviso += mutar( e );
      }
      return aviso;
    }

    // Convierte (fila, columna) en la posicion del arreglo
    int indice( int i, int j ) const
    { return i * columnas + j; }

    // Vacia una celda (muere lo que hubiera)
    void borrar( int k )
    {
      celdas[ k ] = 0;
      edad[ k ] = 0;
    }

  public:
    // Constructor: pide la memoria y deja el mundo vacio y sin mejoras
    Mundo( int f, int c )
    {
      filas = f;
      columnas = c;
      int total = filas * columnas;
      celdas    = new int[ total ];
      edad      = new int[ total ];
      celdasSig = new int[ total ];
      edadSig   = new int[ total ];
      orden     = new int[ total ];
      for( int k = 0; k < total; k++ )
      {
        celdas[ k ] = 0;             // Cada celda empieza vacia
        edad[ k ] = 0;               // y sin edad
      }
      turno = 0;
      bendicion = 0;
      for( int e = 0; e <= NUM_ESPECIES; e++ )
      {
        turnosVivos[ e ] = 0;
        for( int g = 0; g < NUM_GENES; g++ )
          genes[ e ][ g ] = 0;       // Todas las especies empiezan sin mejoras
      }
    }

    // Destructor: devuelve la memoria al heap (con [ ] porque son arreglos)
    ~Mundo( )
    {
      delete [ ] celdas;
      delete [ ] edad;
      delete [ ] celdasSig;
      delete [ ] edadSig;
      delete [ ] orden;
    }

    int getFilas( ) const    { return filas; }
    int getColumnas( ) const { return columnas; }
    int getTurno( ) const    { return turno; }

    // Lo que hay en la celda (i, j)
    int obtenerCelda( int i, int j ) const
    { return celdas[ indice( i, j ) ]; }

    // Pone algo en la celda (i, j). La edad solo vuelve a 0 si cambia el contenido: asi,
    // pintar encima de un individuo de la misma especie no lo "rejuvenece".
    void ponerCelda( int i, int j, int especie )
    {
      int k = indice( i, j );
      if( celdas[ k ] != especie )
        edad[ k ] = 0;
      celdas[ k ] = especie;
    }

    // Vacia todo el tablero (lo usa el editor con la tecla L)
    void vaciar( )
    {
      for( int k = 0; k < filas * columnas; k++ )
        borrar( k );
    }

    // Arma el tablero como texto. Minuscula = joven, MAYUSCULA = adulto.
    // Si (ci, cj) es una celda valida, esa celda se marca como cursor
    // (video inverso; sin colores se marca con un '<').
    string tablero( int ci = -1, int cj = -1, int primeraFila = 0, int limiteFilas = MAX_TAM ) const
    {
      string s;
      int ultimaFila = min( filas, primeraFila + limiteFilas );
      s.reserve( ( ultimaFila - primeraFila ) * ( columnas * 12 + 1 ) );
      for( int i = primeraFila; i < ultimaFila; i++ )
      {
        for( int j = 0; j < columnas; j++ )
        {
          int valor = obtenerCelda( i, j );
          bool adulto = ( esIndividuo( valor ) && edad[ indice( i, j ) ] >= EDAD_ADULTA );
          char ch;
          if( valor == 0 )
            ch = '.';                             // Vacia: punto
          else if( valor == ABISMO )
            ch = '#';                             // Grieta de un terremoto
          else if( valor == FUEGO )
            ch = '*';                             // Fuego
          else if( adulto )
            ch = (char)( 'A' + valor - 1 );       // Adulto: A, B o C
          else
            ch = (char)( 'a' + valor - 1 );       // Joven: a, b o c
          bool cursor = ( i == ci && j == cj );
          s += colorDe( valor, adulto );
          if( cursor && ansiActivo )
            s += "\033[7m";                       // Cursor: letra y espacio en video inverso
          s += ch;
          s += ( cursor && !ansiActivo ) ? '<' : ' ';   // Sin colores, el cursor se marca con '<'
          s += colorReset( );
        }
        s += '\n';
      }
      return s;
    }

    // Cuantos vecinos de una especie hay alrededor de la celda (i, j)
    int contarVecinos( int i, int j, int especie ) const
    {
      int cuenta = 0;
      for( int d = 0; d < 8; d++ )
      {
        int nidx = vecino( i, j, d );
        if( nidx >= 0 && celdas[ nidx ] == especie )
          cuenta++;
      }
      return cuenta;
    }

    // Cuantos individuos de una especie hay en el tablero
    int contarEspecie( int especie ) const
    {
      int n = 0;
      for( int k = 0; k < filas * columnas; k++ )
        if( celdas[ k ] == especie )
          n++;
      return n;
    }

    // Cuantas de las 3 especies siguen vivas (tienen al menos un individuo)
    int especiesVivas( ) const
    {
      int n = 0;
      for( int e = 1; e <= NUM_ESPECIES; e++ )
        if( contarEspecie( e ) > 0 )
          n++;
      return n;
    }

    // Numero (1, 2 o 3) de la unica especie que queda viva, o 0 si no hay
    // exactamente una (hay varias, o ninguna).
    int unicaEspecieViva( ) const
    {
      if( especiesVivas( ) != 1 )
        return 0;
      for( int e = 1; e <= NUM_ESPECIES; e++ )
        if( contarEspecie( e ) > 0 )
          return e;
      return 0;
    }

    // Probabilidad (en %) de morir de forma natural en un turno.
    // El gen de resistencia la baja, pero nunca por debajo de 1%.
    int probMuerte( int especie ) const
    {
      int base;
      if( especie == 1 )
        base = MUERTE_A;               // A: la mas mortal
      else if( especie == 2 )
        base = MUERTE_B;               // B: normal
      else
        base = MUERTE_C;               // C: la que mas vive
      base = base - genes[ especie ][ 0 ];
      if( base < 1 )
        base = 1;
      return base;
    }

    // Probabilidad (en %) de reproducirse en un turno si hay pareja y hueco.
    // El gen de fertilidad y la bendicion la suben.
    int probReproduccion( int especie ) const
    {
      int p;
      if( especie == 1 )
        p = FERTIL_A;                  // A: normal
      else if( especie == 2 )
        p = FERTIL_B;                  // B: normal
      else
        p = FERTIL_C;                  // C: pacifista pero se reproduce mas
      p = p + FERTIL_NIVEL * genes[ especie ][ 1 ];
      if( bendicion > 0 )
        p = p + BENDICION_BONUS;
      if( p > FERTIL_MAXIMA )
        p = FERTIL_MAXIMA;
      return p;
    }

    // Probabilidad (en %) de que el atacante gane el combate contra el rival.
    // La fuerza del atacante la sube y la fuerza del rival (defensa) la baja.
    // C es pacifista: nunca gana un combate ni se defiende; lo unico que puede hacer es que
    // le cueste atraparla: tiene una probabilidad base de escapar y el gen de camuflaje
    // la mejora (nunca por debajo de CAPTURA_MINIMA).
    int probVictoria( int atacante, int rival ) const
    {
      if( rival == 3 )
      {
        int c = CAPTURA_A_VS_C - CAMUFLAJE_NIVEL * genes[ 3 ][ 2 ];
        if( c < CAPTURA_MINIMA )
          c = CAPTURA_MINIMA;
        return c;
      }
      int p = VICTORIA_A_VS_B + FUERZA_NIVEL * genes[ atacante ][ 2 ] - FUERZA_NIVEL * genes[ rival ][ 2 ];
      if( p < 5 )
        p = 5;
      if( p > 95 )
        p = 95;
      return p;
    }

    // Avanza el mundo un turno: fuego, combate, muerte natural, reproduccion, envejecimiento
    // y evolucion. Devuelve el aviso de evolucion de ese turno ("" si no hubo).
    string avanzarTurno( )
    {
      int total = filas * columnas;
      for( int k = 0; k < total; k++ )            // La copia empieza igual al mundo actual
      {
        celdasSig[ k ] = celdas[ k ];
        edadSig[ k ] = edad[ k ];
      }
      propagarFuego( );
      barajarOrden( );
      for( int o = 0; o < total; o++ )
      {
        int idx = orden[ o ];
        int especie = celdas[ idx ];              // Que individuo hay aqui
        if( !esIndividuo( especie ) )
          continue;                               // Vacia, abismo o fuego: no es un individuo
        if( celdasSig[ idx ] != especie )
          continue;                               // Lo mataron en combate este turno
        if( rand( ) % 100 < probMuerte( especie ) )   // Muere de forma natural?
        {
          celdasSig[ idx ] = 0;
          edadSig[ idx ] = 0;
          continue;                               // Un muerto no se reproduce
        }
        int i = idx / columnas;                   // Fila de esta celda
        int j = idx % columnas;                   // Columna de esta celda
        bool peleo = false;
        if( !combatir( idx, i, j, especie, peleo ) )
          continue;                               // El atacante murio en el combate
        if( !peleo )
          reproducir( i, j, especie );
        edadSig[ idx ]++;                         // Envejecimiento
      }
      // El mundo nuevo pasa a ser el actual (se intercambian los punteros, sin copiar nada)
      int * tmp = celdas;  celdas = celdasSig;  celdasSig = tmp;
      tmp = edad;          edad = edadSig;      edadSig = tmp;
      turno++;
      if( bendicion > 0 )
        bendicion--;                              // La bendicion se va gastando
      return evolucionar( );
    }

    // Evento divino: plaga. Cada individuo muere con PLAGA_LETALIDAD% de probabilidad.
    // Devuelve cuantos murieron.
    int plaga( )
    {
      int muertos = 0;
      for( int k = 0; k < filas * columnas; k++ )
      {
        if( esIndividuo( celdas[ k ] ) && rand( ) % 100 < PLAGA_LETALIDAD )
        {
          borrar( k );
          muertos++;
        }
      }
      return muertos;
    }

    // Evento divino: bendicion. Sube la natalidad durante BENDICION_TURNOS turnos.
    void bendecir( )
    { bendicion = BENDICION_TURNOS; }

    // ===================================================================
    // Desastres naturales. Cada uno devuelve cuantos individuos murieron
    // (el incendio es distinto: devuelve 1 si prendio, y despues se propaga solo).
    // ===================================================================

    // Cuantos individuos (de cualquier especie) hay en el tablero
    int totalIndividuos( ) const
    {
      int n = 0;
      for( int k = 0; k < filas * columnas; k++ )
        if( esIndividuo( celdas[ k ] ) )
          n++;
      return n;
    }

    // Convierte una celda en grieta (abismo): mata lo que hubiera y ya nada vive ahi
    void abrirGrieta( int i, int j )
    {
      int k = indice( i, j );
      celdas[ k ] = ABISMO;
      edad[ k ] = 0;
    }

    // Terremoto: se abre una grieta que cruza TODO el tablero de lado a lado (vertical u
    // horizontal) zigzagueando. Es continua (sin huecos en diagonal) y nunca va pegada al
    // borde (siempre queda tierra a los dos lados), asi que de verdad parte la tierra en dos:
    // nadie puede reproducirse al otro lado.
    int terremoto( )
    {
      int antes = totalIndividuos( );
      if( rand( ) % 2 == 0 )                      // Grieta vertical: baja de arriba a abajo
      {
        int j = 1 + rand( ) % ( columnas - 2 );   // Columna interior (1 .. columnas-2)
        for( int i = 0; i < filas; i++ )
        {
          abrirGrieta( i, j );
          j += rand( ) % 3 - 1;                   // Zigzag: -1, 0 o +1
          if( j < 1 )
            j = 1;
          if( j > columnas - 2 )
            j = columnas - 2;
          abrirGrieta( i, j );                    // Une el tramo con el siguiente
        }
      }
      else                                        // Grieta horizontal: cruza de izquierda a derecha
      {
        int i = 1 + rand( ) % ( filas - 2 );      // Fila interior (1 .. filas-2)
        for( int j = 0; j < columnas; j++ )
        {
          abrirGrieta( i, j );
          i += rand( ) % 3 - 1;
          if( i < 1 )
            i = 1;
          if( i > filas - 2 )
            i = filas - 2;
          abrirGrieta( i, j );
        }
      }
      return antes - totalIndividuos( );
    }

    // Meteorito: cae en un punto al azar y deja un crater circular donde muere todo.
    // El radio crece con el tamano del tablero (y varia un poco al azar).
    int meteorito( )
    {
      int antes = totalIndividuos( );
      int menor = ( filas < columnas ) ? filas : columnas;
      int radio = menor / 6;
      if( radio < 1 )
        radio = 1;
      radio += rand( ) % 2;
      int ci = rand( ) % filas;
      int cj = rand( ) % columnas;
      for( int i = 0; i < filas; i++ )
      {
        for( int j = 0; j < columnas; j++ )
        {
          int di = i - ci;
          int dj = j - cj;
          int k = indice( i, j );
          if( di * di + dj * dj <= radio * radio && celdas[ k ] != ABISMO )
            borrar( k );                          // Los individuos y el fuego desaparecen
        }
      }
      return antes - totalIndividuos( );
    }

    // Incendio: prende fuego a un individuo al azar. Desde ahi se propaga solo, turno a turno
    // (ver propagarFuego). Devuelve 1 si prendio o 0 si no habia a quien quemar.
    int incendio( )
    {
      int cuantos = totalIndividuos( );
      if( cuantos == 0 )
        return 0;
      int elegido = rand( ) % cuantos;
      for( int k = 0; k < filas * columnas; k++ )
      {
        if( esIndividuo( celdas[ k ] ) )
        {
          if( elegido == 0 )
          {
            celdas[ k ] = FUEGO;
            edad[ k ] = 0;
            return 1;
          }
          elegido--;
        }
      }
      return 0;
    }

    // Inundacion: una franja de 1 o 2 filas (o columnas) enteras queda bajo el agua y muere
    // todo lo que hubiera ahi. El agua tambien apaga el fuego.
    int inundacion( )
    {
      int antes = totalIndividuos( );
      int ancho = 1 + rand( ) % 2;
      bool porFilas = ( rand( ) % 2 == 0 );
      int largo = porFilas ? filas : columnas;
      int inicio = rand( ) % largo;
      for( int i = 0; i < filas; i++ )
      {
        for( int j = 0; j < columnas; j++ )
        {
          int pos = porFilas ? i : j;
          int k = indice( i, j );
          if( pos >= inicio && pos < inicio + ancho && celdas[ k ] != ABISMO )
            borrar( k );
        }
      }
      return antes - totalIndividuos( );
    }

    // Epidemia: golpea a la especie con MAS individuos (si hay empate, a una de ellas al azar):
    // muere EPIDEMIA_LETALIDAD% de ellos. En 'especie' devuelve a cual golpeo (0 si no habia nadie).
    int epidemia( int & especie )
    {
      int mayor = 0;
      int empatadas = 0;
      especie = 0;
      for( int e = 1; e <= NUM_ESPECIES; e++ )
      {
        int n = contarEspecie( e );
        if( n > mayor )
        {
          mayor = n;
          especie = e;
          empatadas = 1;
        }
        else if( n == mayor && n > 0 )
        {
          empatadas++;
          if( rand( ) % empatadas == 0 )          // Elige al azar entre las empatadas
            especie = e;
        }
      }
      if( especie == 0 )
        return 0;
      int muertos = 0;
      for( int k = 0; k < filas * columnas; k++ )
      {
        if( celdas[ k ] == especie && rand( ) % 100 < EPIDEMIA_LETALIDAD )
        {
          borrar( k );
          muertos++;
        }
      }
      return muertos;
    }

    // Turno, poblacion y genes de cada especie, como texto
    string estadoTexto( ) const
    {
      ostringstream s;
      s << "Turno " << turno << "  |  Poblacion: "
        << colorDe( 1, true ) << "A=" << contarEspecie( 1 ) << colorReset( ) << "  "
        << colorDe( 2, true ) << "B=" << contarEspecie( 2 ) << colorReset( ) << "  "
        << colorDe( 3, true ) << "C=" << contarEspecie( 3 ) << colorReset( ) << '\n';
      if( bendicion > 0 )
        s << "Bendicion activa: " << bendicion << " turnos" << '\n';
      else
        s << '\n';                                // Linea vacia: asi el menu no se mueve
      s << "Genes (nivel 0-" << MAX_NIVEL << "):" << '\n';
      for( int e = 1; e <= NUM_ESPECIES; e++ )
        s << "  " << colorDe( e, true ) << (char)( 'A' + e - 1 ) << colorReset( )
          << ":  resistencia " << genes[ e ][ 0 ]
          << "   fertilidad " << genes[ e ][ 1 ]
          << ( e == 3 ? "   camuflaje " : "   fuerza " ) << genes[ e ][ 2 ] << '\n';
      return s.str( );
    }

    // Guarda el mundo completo (tablero, edades, genes, turno) en un archivo de texto.
    bool guardar( const string & ruta, const string & nombre ) const
    {
      ofstream f( ruta.c_str( ) );
      if( !f )
        return false;
      f << CABECERA << endl;                      // Cabecera para reconocer el formato
      f << nombre << endl;
      f << filas << ' ' << columnas << ' ' << turno << ' ' << bendicion << endl;
      for( int e = 1; e <= NUM_ESPECIES; e++ )
        f << turnosVivos[ e ] << ' ' << genes[ e ][ 0 ] << ' ' << genes[ e ][ 1 ]
          << ' ' << genes[ e ][ 2 ] << endl;
      for( int k = 0; k < filas * columnas; k++ )
        f << celdas[ k ] << ' ';
      f << endl;
      for( int k = 0; k < filas * columnas; k++ )
        f << edad[ k ] << ' ';
      f << endl;
      return f.good( );
    }

    // Lee un mundo guardado. Devuelve un Mundo nuevo (quien lo reciba debe hacerle
    // delete) o NULL si el archivo no existe o esta danado.
    static Mundo * cargar( const string & ruta, string & nombre )
    {
      ifstream f( ruta.c_str( ) );
      if( !f )
        return NULL;
      string cabecera;
      getline( f, cabecera );
      if( cabecera != CABECERA )
        return NULL;
      getline( f, nombre );
      int fi, co, tu, be;
      if( !( f >> fi >> co >> tu >> be ) )
        return NULL;
      if( fi < MIN_TAM || fi > MAX_TAM || co < MIN_TAM || co > MAX_TAM || tu < 0 || be < 0 )
        return NULL;
      Mundo * m = new Mundo( fi, co );
      m->turno = tu;
      m->bendicion = be;
      for( int e = 1; e <= NUM_ESPECIES; e++ )
      {
        if( !( f >> m->turnosVivos[ e ] >> m->genes[ e ][ 0 ] >> m->genes[ e ][ 1 ] >> m->genes[ e ][ 2 ] )
            || m->turnosVivos[ e ] < 0 )
        {
          delete m;
          return NULL;
        }
        for( int g = 0; g < NUM_GENES; g++ )
        {
          if( m->genes[ e ][ g ] < 0 || m->genes[ e ][ g ] > MAX_NIVEL )
          {
            delete m;
            return NULL;
          }
        }
      }
      for( int k = 0; k < fi * co; k++ )
      {
        int v;
        if( !( f >> v ) || v < 0 || v > FUEGO )
        {
          delete m;
          return NULL;
        }
        m->celdas[ k ] = v;
      }
      for( int k = 0; k < fi * co; k++ )
      {
        int v;
        if( !( f >> v ) || v < 0 )
        {
          delete m;
          return NULL;
        }
        m->edad[ k ] = v;
      }
      return m;
    }
};                                   // cierre de la clase

// ===========================================================================
// 4. Terminal: teclas sin Enter, pausas y "pintar" una pantalla
// ===========================================================================

// Codigos de las teclas especiales que devuelve leerTecla()
const int TECLA_ARRIBA = 1001;
const int TECLA_ABAJO  = 1002;
const int TECLA_IZQ    = 1003;
const int TECLA_DER    = 1004;
const int TECLA_SUPR   = 1005;

static bool crudoActivo = false;     // true mientras la terminal esta en modo "crudo"
#ifndef _WIN32
static termios terminalOriginal;     // Configuracion de la terminal antes de pasar a crudo
#endif

// Modo crudo: las teclas llegan al instante (sin Enter) y no se escriben en pantalla.
// En Windows _getch() ya funciona asi, por eso ahi no hace nada.
static void modoCrudo( bool activar )
{
#ifndef _WIN32
  if( activar && !crudoActivo )
  {
    if( tcgetattr( 0, &terminalOriginal ) != 0 )
      return;                                     // La entrada no es una terminal
    termios crudo = terminalOriginal;
    crudo.c_lflag &= ~( ICANON | ECHO );
    crudo.c_cc[ VMIN ] = 1;
    crudo.c_cc[ VTIME ] = 0;
    tcsetattr( 0, TCSANOW, &crudo );
    crudoActivo = true;
  }
  else if( !activar && crudoActivo )
  {
    tcsetattr( 0, TCSANOW, &terminalOriginal );
    crudoActivo = false;
  }
#else
  (void) activar;
#endif
}

// Activa el modo crudo mientras viva el objeto y lo apaga al salir del bloque, pero solo si
// lo activo el mismo (si una pantalla de mas arriba ya lo tenia activo, lo deja como estaba).
class ModoCrudoLocal
{
  private:
    bool propio;
    ModoCrudoLocal( const ModoCrudoLocal & );
    ModoCrudoLocal & operator=( const ModoCrudoLocal & );
  public:
    ModoCrudoLocal( )  { propio = !crudoActivo; modoCrudo( true ); }
    ~ModoCrudoLocal( ) { if( propio ) modoCrudo( false ); }
};

// Se registra con atexit: pase lo que pase al cerrar el programa, la terminal queda normal.
static void restaurarTerminal( )
{
  modoCrudo( false );
}

#ifndef _WIN32
// Hay una tecla esperando? Espera como maximo ms milisegundos.
static bool hayEntrada( int ms )
{
  fd_set conj;
  FD_ZERO( &conj );
  FD_SET( 0, &conj );
  timeval tv;
  tv.tv_sec = ms / 1000;
  tv.tv_usec = ( ms % 1000 ) * 1000;
  return select( 1, &conj, NULL, NULL, &tv ) > 0;
}
#endif

// Espera una tecla y la devuelve. Las flechas y Supr se devuelven como TECLA_*.
// Enter es 10 o 13, Esc es 27. Si se acaba la entrada (EOF) cierra el programa.
static int leerTecla( )
{
#ifdef _WIN32
  int c = _getch( );
  if( c == 0 || c == 224 )                        // Tecla especial: llegan dos codigos
  {
    int d = _getch( );
    if( d == 72 ) return TECLA_ARRIBA;
    if( d == 80 ) return TECLA_ABAJO;
    if( d == 75 ) return TECLA_IZQ;
    if( d == 77 ) return TECLA_DER;
    if( d == 83 ) return TECLA_SUPR;
    return 0;
  }
  return c;
#else
  ModoCrudoLocal crudo;                           // Si nadie activo el modo crudo, lo hago yo
  unsigned char c;
  if( read( 0, &c, 1 ) <= 0 )                     // Se acabo la entrada
  {
    modoCrudo( false );
    cout << endl;
    exit( 0 );
  }
  int tecla = c;
  if( c == 27 && hayEntrada( 50 ) )               // Esc seguido de mas bytes: flecha o Supr
  {
    unsigned char c2 = 0, c3 = 0;
    if( read( 0, &c2, 1 ) == 1 && ( c2 == '[' || c2 == 'O' ) && read( 0, &c3, 1 ) == 1 )
    {
      if( c3 == 'A' )      tecla = TECLA_ARRIBA;
      else if( c3 == 'B' ) tecla = TECLA_ABAJO;
      else if( c3 == 'C' ) tecla = TECLA_DER;
      else if( c3 == 'D' ) tecla = TECLA_IZQ;
      else if( c3 == '3' )                        // Supr llega como Esc [ 3 ~
      {
        unsigned char c4;
        if( read( 0, &c4, 1 ) == 1 )
          tecla = TECLA_SUPR;
      }
      else                 tecla = 0;
    }
  }
  return tecla;
#endif
}

// Espera una tecla como maximo ms milisegundos. Devuelve la tecla, o -1 si paso el
// tiempo sin que se pulsara ninguna. Es lo que hace que la simulacion avance sola
// y a la vez responda al instante cuando el jugador pulsa algo.
static int esperarTecla( int ms )
{
#ifdef _WIN32
  int espera = 0;
  while( !_kbhit( ) )
  {
    if( espera >= ms )
      return -1;
    Sleep( 10 );
    espera += 10;
  }
  return leerTecla( );
#else
  if( !hayEntrada( ms ) )
    return -1;
  return leerTecla( );
#endif
}

// Activa los colores ANSI. En Windows hay que pedirle a la consola que los entienda
// (Windows 10 o superior); si no puede, el juego sigue en blanco y negro.
static void activarAnsi( )
{
#ifdef _WIN32
  HANDLE h = GetStdHandle( STD_OUTPUT_HANDLE );
  DWORD modo = 0;
  if( h != INVALID_HANDLE_VALUE && GetConsoleMode( h, &modo ) )
    if( SetConsoleMode( h, modo | ENABLE_VIRTUAL_TERMINAL_PROCESSING ) )
      ansiActivo = true;
#else
  ansiActivo = ( isatty( 1 ) != 0 );              // Solo si la salida es una terminal
#endif
}

struct TamConsola
{
  int filas;
  int columnas;
};

static TamConsola tamConsola( )
{
#ifdef _WIN32
  CONSOLE_SCREEN_BUFFER_INFO info;
  if( GetConsoleScreenBufferInfo( GetStdHandle( STD_OUTPUT_HANDLE ), &info ) )
    return { info.srWindow.Bottom - info.srWindow.Top + 1,
             info.srWindow.Right - info.srWindow.Left + 1 };
#else
  struct winsize info;
  if( ioctl( STDOUT_FILENO, TIOCGWINSZ, &info ) == 0 )
    return { info.ws_row, info.ws_col };
#endif
  return { 0, 0 };
}

// Limita el cuadro al area visible. La ultima columna se reserva porque algunas
// consolas bajan de linea al escribir en ella. Los colores no ocupan columnas.
static void pintar( const string & cuadro )
{
  TamConsola tam = tamConsola( );
  string salida = ansiActivo ? "\033[H" : "";
  salida.reserve( cuadro.size( ) + cuadro.size( ) / 4 + 16 );
  int fila = 1;
  int columna = 0;
  for( size_t k = 0; k < cuadro.size( ); k++ )
  {
    char c = cuadro[ k ];
    if( c == '\n' )
    {
      if( tam.filas > 0 && fila == tam.filas )
        break;
      if( ansiActivo )
        salida += "\033[K";
      salida += '\n';
      fila++;
      columna = 0;
    }
    else if( ansiActivo && c == '\033' )
    {
      // El cuadro solo contiene secuencias de color y video inverso.
      size_t fin = cuadro.find( 'm', k + 1 );
      if( fin == string::npos )
        break;
      salida.append( cuadro, k, fin - k + 1 );
      k = fin;
    }
    else if( tam.columnas == 0 || columna < tam.columnas - 1 )
    {
      salida += c;
      columna++;
    }
  }
  if( ansiActivo )
    salida += "\033[0m\033[K\033[J";
#ifdef _WIN32
  else if( tam.filas > 0 )
    system( "cls" );
#endif
  cout << salida << flush;
}

// Quita los saltos de linea del final de un texto
static string quitarSaltos( string s )
{
  while( !s.empty( ) && s[ s.size( ) - 1 ] == '\n' )
    s.erase( s.size( ) - 1 );
  return s;
}

// Devuelve las ultimas k lineas de un texto (para mostrar los ultimos avisos de evolucion)
static string ultimasLineas( const string & texto, int k )
{
  size_t pos = texto.size( );
  int lineas = 0;
  while( pos > 0 )
  {
    pos--;
    if( texto[ pos ] == '\n' && pos + 1 < texto.size( ) )
    {
      lineas++;
      if( lineas == k )
        return texto.substr( pos + 1 );
    }
  }
  return texto;
}

// ===========================================================================
// 5. Lectura de datos y partidas guardadas
// ===========================================================================

// Lee un entero por teclado (con Enter) y no devuelve hasta que este dentro de [minv, maxv].
// Si el valor es invalido, el aviso aparece en la misma linea del prompt en vez de agregar
// lineas nuevas hacia abajo.
// Si se acaba la entrada (EOF / Ctrl+Z / Ctrl+D) corta el programa en vez de quedarse
// en un bucle infinito.
static int leerEnteroEnRango( const string & prompt, int minv, int maxv )
{
  int v;
  bool invalido = false;
  while( true )
  {
    if( invalido )
    {
      if( ansiActivo )
        cout << "\033[A\r\033[K";                 // Sube a la linea del prompt y la borra
      cout << "(entre " << minv << " y " << maxv << ") ";
    }
    cout << prompt << flush;
    if( cin >> v )
    {
      cin.ignore( numeric_limits<streamsize>::max( ), '\n' );   // Descarta el resto de la linea
      if( v >= minv && v <= maxv )
        return v;                                 // Valor valido: listo
    }
    else
    {
      if( cin.eof( ) )                            // Ya no hay mas entrada
      {
        cout << endl;
        exit( 0 );
      }
      cin.clear( );                               // Quita el estado de error de cin
      cin.ignore( numeric_limits<streamsize>::max( ), '\n' ); // Descarta el resto de la linea
    }
    invalido = true;
  }
}

// Elige una opcion de un menu con UNA tecla (sin Enter). Solo acepta digitos
// entre minv y maxv; cualquier otra tecla se ignora.
static int leerOpcion( int minv, int maxv )
{
  ModoCrudoLocal crudo;              // Si la simulacion ya lo activo, no lo apago al salir
  while( true )
  {
    int t = leerTecla( );
    if( t >= '0' + minv && t <= '0' + maxv )
      return t - '0';
  }
}

// Pide el nombre de la partida (maximo MAX_NOMBRE caracteres)
static string leerNombre( const string & prompt )
{
  string n;
  cout << prompt << flush;
  if( !getline( cin, n ) )
    exit( 0 );                                    // Se acabo la entrada
  if( n.empty( ) )
    n = "Partida";
  if( (int) n.size( ) > MAX_NOMBRE )
    n = n.substr( 0, MAX_NOMBRE );
  return n;
}

// Nombre del archivo de cada ranura: partida1.sav, partida2.sav, ...
static string rutaRanura( int s )
{
  return string( "partida" ) + (char)( '0' + s ) + ".sav";
}

// Lee solo el nombre y el tamano de una partida guardada (para listarlas).
static bool leerResumen( const string & ruta, string & nombre, int & f, int & c )
{
  ifstream arch( ruta.c_str( ) );
  if( !arch )
    return false;
  string cabecera;
  getline( arch, cabecera );
  if( cabecera != CABECERA )
    return false;
  getline( arch, nombre );
  return ( arch >> f >> c ) ? true : false;
}

// Las ranuras de guardado con su nombre o "(vacia)", como texto
static string textoRanuras( )
{
  ostringstream s;
  for( int k = 1; k <= MAX_RANURAS; k++ )
  {
    string nombre;
    int f, c;
    s << "  " << k << ". ";
    if( leerResumen( rutaRanura( k ), nombre, f, c ) )
      s << nombre << " (" << f << "x" << c << ")" << '\n';
    else
      s << "(vacia)" << '\n';
  }
  return s.str( );
}

// ===========================================================================
// 6. Pantallas
// ===========================================================================

// Pantalla de inicio. Devuelve 1 (nueva simulacion), 2 (cargar partida) o 3 (salir).
// mensaje: aviso opcional que se muestra al final (por ejemplo, "No se pudo cargar...").
static int pantallaInicio( const string & mensaje )
{
  ostringstream f;
  f << "========================================" << '\n';
  f << "        SIMULADOR DE ECOSISTEMA"           << '\n';
  f << "========================================" << '\n';
  f << "  Especies:  " << colorDe( 1, true ) << "A" << colorReset( )
    << "    " << colorDe( 2, true ) << "B" << colorReset( )
    << "    " << colorDe( 3, true ) << "C" << colorReset( ) << '\n';
  f << "  minuscula = joven   MAYUSCULA = adulto"  << '\n';
  f << "----------------------------------------" << '\n';
  f << "  1. Nueva simulacion"                     << '\n';
  f << "  2. Cargar partida"                       << '\n';
  f << "  3. Salir"                                << '\n';
  f << "----------------------------------------" << '\n';
  f << "  Opcion: ";
  if( !mensaje.empty( ) )
    f << "\n\n" << mensaje;
  pintar( f.str( ) );
  return leerOpcion( 1, 3 );
}

// Texto del "pincel" del editor: la especie con su color, o "borrar"
static string nombrePincel( int pincel )
{
  if( pincel == 0 )
    return "borrar";
  return string( colorDe( pincel, true ) ) + (char)( 'A' + pincel - 1 ) + colorReset( );
}

// Editor con cursor: te mueves por el tablero y pones la especie justo donde esta el cursor.
//
//   Flechas o WASD : mover el cursor
//   1 / 2 / 3      : poner A / B / C en el cursor (y quedan como pincel)
//   0              : borrar en el cursor (y el pincel pasa a ser "borrar")
//   Espacio        : poner el pincel actual
//   Supr           : borrar en el cursor sin cambiar el pincel
//   P              : modo pintar: al mover el cursor se pinta con el pincel
//   L (dos veces)  : limpiar todo el tablero
//   Enter o Esc    : terminar
static void editarMundo( Mundo & m, const string & titulo )
{
  int primeraFila = 0;               // Primera fila visible del tablero
  int ci = 0;                        // Fila del cursor
  int cj = 0;                        // Columna del cursor
  int pincel = 1;                    // Que se pone con Espacio (0 = borrar)
  bool pintando = false;             // Modo pintar
  bool pidioLimpiar = false;         // Ya pulso L una vez?
  bool editando = true;
  ModoCrudoLocal crudo;              // Si la simulacion ya lo activo, no lo apago al salir
  while( editando )
  {
    ostringstream f;
    const int filasInterfaz = 11;
    int alto = tamConsola( ).filas;
    int visibles = alto > 0 ? min( m.getFilas( ), max( 1, alto - filasInterfaz ) ) : m.getFilas( );
    primeraFila = min( primeraFila, m.getFilas( ) - visibles );
    if( ci < primeraFila )
      primeraFila = ci;
    else if( ci >= primeraFila + visibles )
      primeraFila = ci - visibles + 1;

    f << "=== " << titulo << " ===";
    if( visibles < m.getFilas( ) )
      f << "  (filas " << primeraFila << "-" << primeraFila + visibles - 1 << ")";
    f << '\n';
    f << m.tablero( ci, cj, primeraFila, visibles ) << '\n';
    f << "Cursor: fila " << ci << ", columna " << cj
      << "   Pincel: " << nombrePincel( pincel )
      << "   Pintar al mover: " << ( pintando ? "SI" : "NO" ) << '\n';
    f << '\n';
    f << "  Flechas / WASD : mover el cursor"                       << '\n';
    f << "  1 2 3          : poner A / B / C aqui    0 : borrar"    << '\n';
    f << "  Espacio        : poner el pincel         Supr : borrar" << '\n';
    f << "  P              : modo pintar (al mover se pinta)"       << '\n';
    f << "  L              : limpiar todo (pulsala dos veces)"      << '\n';
    f << "  Enter / Esc    : terminar"                              << '\n';
    if( pidioLimpiar )
      f << '\n' << "Pulsa L otra vez para limpiar TODO el tablero (otra tecla cancela).";
    pintar( f.str( ) );

    int t = leerTecla( );
    bool eraL = ( t == 'l' || t == 'L' );
    bool seMovio = false;
    if( t == TECLA_ARRIBA || t == 'w' || t == 'W' )
    {
      if( ci > 0 ) { ci--; seMovio = true; }
    }
    else if( t == TECLA_ABAJO || t == 's' || t == 'S' )
    {
      if( ci < m.getFilas( ) - 1 ) { ci++; seMovio = true; }
    }
    else if( t == TECLA_IZQ || t == 'a' || t == 'A' )
    {
      if( cj > 0 ) { cj--; seMovio = true; }
    }
    else if( t == TECLA_DER || t == 'd' || t == 'D' )
    {
      if( cj < m.getColumnas( ) - 1 ) { cj++; seMovio = true; }
    }
    else if( t >= '0' && t <= '3' )
    {
      pincel = t - '0';
      m.ponerCelda( ci, cj, pincel );
    }
    else if( t == ' ' )
      m.ponerCelda( ci, cj, pincel );
    else if( t == TECLA_SUPR || t == 8 || t == 127 )
      m.ponerCelda( ci, cj, 0 );
    else if( t == 'p' || t == 'P' )
    {
      pintando = !pintando;
      if( pintando )
        m.ponerCelda( ci, cj, pincel );           // Empieza pintando donde esta parado
    }
    else if( eraL )
    {
      if( pidioLimpiar )
      {
        m.vaciar( );
        pidioLimpiar = false;
      }
      else
        pidioLimpiar = true;
    }
    else if( t == 10 || t == 13 || t == 27 )
      editando = false;

    if( seMovio && pintando )
      m.ponerCelda( ci, cj, pincel );
    if( !eraL )
      pidioLimpiar = false;                       // Cualquier otra tecla cancela el "limpiar"
  }
}

// "1 individuo" / "5 individuos"
static string individuos( int n )
{
  ostringstream r;
  r << n << ( n == 1 ? " individuo" : " individuos" );
  return r.str( );
}

// Aplica el desastre numero n (1 a 6) y devuelve el mensaje con lo que paso.
//   1 terremoto, 2 meteorito, 3 incendio, 4 inundacion, 5 epidemia, 6 plaga.
static string aplicarDesastre( Mundo & m, int n )
{
  ostringstream r;
  if( n == 1 )
    r << "TERREMOTO: la tierra se parte (#). Murieron " << individuos( m.terremoto( ) ) << ".";
  else if( n == 2 )
    r << "METEORITO: un crater arrasa una zona. Murieron " << individuos( m.meteorito( ) ) << ".";
  else if( n == 3 )
  {
    if( m.incendio( ) == 1 )
      r << "INCENDIO: el fuego (*) se propaga turno a turno.";
    else
      r << "INCENDIO: no habia a quien quemar.";
  }
  else if( n == 4 )
    r << "INUNDACION: el agua barre una franja. Murieron " << individuos( m.inundacion( ) ) << ".";
  else if( n == 5 )
  {
    int especie;
    int muertos = m.epidemia( especie );
    if( especie == 0 )
      r << "EPIDEMIA: no habia a quien contagiar.";
    else
      r << "EPIDEMIA: golpea a la especie " << (char)( 'A' + especie - 1 )
        << ". Murieron " << individuos( muertos ) << ".";
  }
  else
    r << "PLAGA: murieron " << individuos( m.plaga( ) ) << ".";
  return r.str( );
}

// Un desastre al azar entre los 6 (lo usa el modo "desastres al azar")
static string desastreAlAzar( Mundo & m )
{
  return aplicarDesastre( m, 1 + rand( ) % 6 );
}

// Menu de desastres y eventos divinos (manual). Devuelve el mensaje con lo que
// paso ("" si no hizo nada).
static string eventoDivino( Mundo & m )
{
  ostringstream f;
  f << "=== DESASTRES Y EVENTOS DIVINOS ===" << '\n' << '\n';
  f << "  Desastres:" << '\n';
  f << "  1. Terremoto   (una grieta parte la tierra de lado a lado)" << '\n';
  f << "  2. Meteorito   (un crater arrasa una zona)" << '\n';
  f << "  3. Incendio    (el fuego se propaga entre vecinos)" << '\n';
  f << "  4. Inundacion  (el agua barre una franja)" << '\n';
  f << "  5. Epidemia    (golpea a la especie mas numerosa)" << '\n';
  f << "  6. Plaga       (mata ~" << PLAGA_LETALIDAD << "% de los individuos al azar)" << '\n' << '\n';
  f << "  Bendicion:" << '\n';
  f << "  7. Bendicion   (+" << BENDICION_BONUS << "% de natalidad durante " << BENDICION_TURNOS << " turnos)" << '\n' << '\n';
  f << "  8. Volver" << '\n' << '\n';
  f << "  Opcion: ";
  pintar( f.str( ) );
  int op = leerOpcion( 1, 8 );
  if( op >= 1 && op <= 6 )
    return aplicarDesastre( m, op );
  if( op == 7 )
  {
    m.bendecir( );
    return "Una bendicion cae sobre el mundo.";
  }
  return "";
}

// Guarda la partida en una de las ranuras. Devuelve el mensaje con el resultado.
static string guardarPartida( const Mundo & m, const string & nombre )
{
  pintar( "=== GUARDAR PARTIDA ===\n\n" + textoRanuras( ) + "  0. Cancelar\n\n  Ranura: " );
  int s = leerOpcion( 0, MAX_RANURAS );
  if( s == 0 )
    return "Guardado cancelado.";
  string otro;
  int f, c;
  if( leerResumen( rutaRanura( s ), otro, f, c ) )
  {
    ostringstream q;
    q << "=== GUARDAR PARTIDA ===" << '\n' << '\n';
    q << "La ranura " << s << " ya tiene una partida (" << otro << ")." << '\n';
    q << "Sobrescribir?" << '\n' << '\n';
    q << "  1. Si" << '\n' << "  0. No" << '\n' << '\n' << "  Opcion: ";
    pintar( q.str( ) );
    if( leerOpcion( 0, 1 ) == 0 )
      return "Guardado cancelado.";
  }
  ostringstream r;
  if( m.guardar( rutaRanura( s ), nombre ) )
    r << "Partida guardada en la ranura " << s << ".";
  else
    r << "No se pudo guardar la partida.";
  return r.str( );
}

// Pantalla de resultado: se muestra cuando la partida termina. Dice quien gano (o
// que hubo extincion total), el tablero final y los datos de cada especie, y deja
// guardar la partida o volver al menu.
// ganadora: 1, 2 o 3 si gano esa especie; 0 si todas se extinguieron.
static void pantallaResultado( const Mundo & m, const string & nombre, int ganadora )
{
  string mensaje = "";
  while( true )
  {
    ostringstream f;
    f << "========================================" << '\n';
    f << "         FIN DE LA SIMULACION"            << '\n';
    f << "========================================" << '\n';
    if( ganadora != 0 )
      f << "  " << colorDe( ganadora, true ) << "GANA LA ESPECIE " << (char)( 'A' + ganadora - 1 )
        << colorReset( ) << "  (es la unica que quedo en pie)" << '\n';
    else
      f << "  EXTINCION TOTAL: no sobrevivio ninguna especie. Nadie gana." << '\n';
    f << "  Partida: " << nombre << '\n' << '\n';
    ostringstream pie;
    pie << m.estadoTexto( ) << '\n';
    pie << "  1. Guardar partida" << '\n';
    pie << "  2. Volver al menu"  << '\n';
    pie << '\n' << mensaje;
    string encabezado = f.str( );
    string controles = pie.str( );
    int alto = tamConsola( ).filas;
    int reservadas = count( encabezado.begin( ), encabezado.end( ), '\n' )
                   + count( controles.begin( ), controles.end( ), '\n' ) + 3;
    int visibles = alto > 0 ? min( m.getFilas( ), max( 1, alto - reservadas ) ) : m.getFilas( );
    if( visibles < m.getFilas( ) )
      f << "Mostrando " << visibles << " de " << m.getFilas( ) << " filas" << '\n';
    f << m.tablero( -1, -1, 0, visibles ) << '\n' << controles;
    pintar( f.str( ) );

    if( leerOpcion( 1, 2 ) == 2 )
      break;
    mensaje = guardarPartida( m, nombre );
  }
}

// "Velocidad: [####----] 4/8 (350 ms por turno)   AVANZANDO"
static string textoVelocidad( int nivel, bool pausado )
{
  ostringstream s;
  s << "Velocidad: [";
  for( int k = 1; k <= NIVELES_VEL; k++ )
    s << ( k <= nivel ? '#' : '-' );
  s << "] " << nivel << "/" << NIVELES_VEL
    << "  (" << MS_NIVEL[ nivel - 1 ] << " ms por turno)   "
    << ( pausado ? "PAUSADO" : "AVANZANDO" );
  return s.str( );
}

// Texto del modo de desastres al azar (0 = apagado, 1 = ocasionales, 2 = frecuentes)
static string textoDesastres( int modo )
{
  if( modo == 1 )
    return "Desastres: AL AZAR, ocasionales (~2% por turno) + manuales (opcion 4)";
  if( modo == 2 )
    return "Desastres: AL AZAR, frecuentes (~6% por turno) + manuales (opcion 4)";
  return "Desastres: solo manuales (opcion 4)";
}

// Pantalla de una partida. La simulacion AVANZA SOLA; el jugador controla la velocidad,
// pausa, lanza desastres (a mano o al azar), edita, guarda o sale, y todo se redibuja en el
// mismo lugar. La partida termina cuando gana la ultima especie en pie (cuando antes
// compitieron al menos dos) o hay extincion total.
static void simular( Mundo & m, const string & nombre )
{
  int nivel = NIVEL_INICIAL;         // Nivel de velocidad actual (1..NIVELES_VEL)
  bool pausado = false;
  int desastresAuto = 0;             // 0 = solo manuales, 1 = al azar ocasionales, 2 = frecuentes
  string mensaje = "";               // Resultado de la ultima accion (desastre, guardado...)
  string historial = "";             // Ultimos avisos de evolucion
  bool huboVida = false;             // Alguna vez hubo individuos en esta partida
  bool huboCompetencia = false;      // Alguna vez hubo 2 o mas especies a la vez
  bool revisarFin = false;           // Solo se mira si termino despues de un turno o un evento
  bool dentro = true;
  ModoCrudoLocal crudo;              // Teclas al instante y sin que se escriban en pantalla
  while( dentro )
  {
    // --- Estado de la competencia ---
    int vivas = m.especiesVivas( );
    if( vivas >= 1 )
      huboVida = true;
    if( vivas >= 2 )
      huboCompetencia = true;

    // --- Fin de la partida ---
    // Gana la ultima especie en pie (si antes hubo competencia). Si todas se extinguen,
    // nadie gana. Editar el mundo nunca termina la partida por si solo.
    if( revisarFin )
    {
      if( vivas == 1 && huboCompetencia )
      {
        pantallaResultado( m, nombre, m.unicaEspecieViva( ) );
        break;
      }
      if( vivas == 0 && huboVida )
      {
        pantallaResultado( m, nombre, 0 );
        break;
      }
    }
    revisarFin = false;

    // --- Dibujo de la pantalla ---
    ostringstream pie;
    pie << m.estadoTexto( ) << '\n';
    pie << textoVelocidad( nivel, pausado ) << '\n';
    pie << textoDesastres( desastresAuto ) << '\n';
    if( huboCompetencia )
      pie << "Objetivo: que quede una sola especie viva." << '\n';
    else
      pie << "Aviso: sin dos especies no hay ganador. Agrega otra en Editar mundo." << '\n';
    pie << "Leyenda: " << colorDe( 0, false ) << "." << colorReset( ) << " vacio   "
      << colorDe( ABISMO, false ) << "#" << colorReset( ) << " grieta   "
      << colorDe( FUEGO, false ) << "*" << colorReset( ) << " fuego" << '\n';
    pie << '\n';
    pie << "  1. Pausar / Reanudar"             << '\n';
    pie << "  2. Aumentar velocidad   (+)"      << '\n';
    pie << "  3. Disminuir velocidad  (-)"      << '\n';
    pie << "  4. Desastres y eventos divinos"   << '\n';
    pie << "  5. Desastres al azar: " << ( desastresAuto == 0 ? "NO" : desastresAuto == 1 ? "OCASIONALES" : "FRECUENTES" )
      << "  (pulsa para cambiar)" << '\n';
    pie << "  6. Editar mundo"                  << '\n';
    pie << "  7. Guardar partida"               << '\n';
    pie << "  8. Volver al menu"                << '\n';
    pie << '\n' << mensaje << '\n';
    pie << quitarSaltos( ultimasLineas( historial, 3 ) );

    string controles = pie.str( );
    int alto = tamConsola( ).filas;
    int filasPie = count( controles.begin( ), controles.end( ), '\n' ) + 1;
    if( alto > 0 && 2 + m.getFilas( ) + filasPie > alto )
    {
      pie.str( "" );
      pie << m.estadoTexto( );
      pie << textoVelocidad( nivel, pausado ) << '\n';
      pie << textoDesastres( desastresAuto ) << '\n';
      pie << "1 Pausa  2 Mas rapido  3 Mas lento" << '\n';
      pie << "4 Desastres  5 Al azar  6 Editar" << '\n';
      pie << "7 Guardar  8 Menu  |  # grieta  * fuego";
      if( !mensaje.empty( ) )
        pie << '\n' << mensaje;
      string ultimoAviso = quitarSaltos( ultimasLineas( historial, 1 ) );
      if( !ultimoAviso.empty( ) )
        pie << '\n' << ultimoAviso;
      controles = pie.str( );
      filasPie = count( controles.begin( ), controles.end( ), '\n' ) + 1;
    }

    int visibles = alto > 0 ? min( m.getFilas( ), max( 1, alto - filasPie - 1 ) ) : m.getFilas( );
    ostringstream f;
    f << "=== " << nombre << " ===";
    if( visibles < m.getFilas( ) )
      f << "  (" << visibles << "/" << m.getFilas( ) << " filas visibles)";
    f << '\n' << m.tablero( -1, -1, 0, visibles );
    if( alto == 0 || 2 + visibles + filasPie <= alto )
      f << '\n';
    f << controles;
    pintar( f.str( ) );

    int t;
    if( pausado )
      t = leerTecla( );                           // En pausa: espera hasta que pulse algo
    else
      t = esperarTecla( MS_NIVEL[ nivel - 1 ] );  // Avanzando: espera lo que dura un turno

    if( t == -1 )                                 // Paso el tiempo sin tecla: avanza un turno
    {
      historial += m.avanzarTurno( );
      historial = ultimasLineas( historial, 3 );  // Solo se guardan los ultimos avisos
      if( desastresAuto > 0 && rand( ) % 100 < ( desastresAuto == 1 ? AUTO_OCASIONAL : AUTO_FRECUENTE ) )
      {
        ostringstream a;                          // Desastre al azar
        a << "[Turno " << m.getTurno( ) << "] " << desastreAlAzar( m );
        mensaje = a.str( );
      }
      revisarFin = true;
      continue;
    }

    mensaje = "";                                 // Cualquier tecla borra el mensaje anterior
    if( t == '1' || t == ' ' )
      pausado = !pausado;
    else if( t == '2' || t == '+' || t == '=' )
    {
      if( nivel < NIVELES_VEL )
        nivel++;
    }
    else if( t == '3' || t == '-' || t == '_' )
    {
      if( nivel > 1 )
        nivel--;
    }
    else if( t == '4' )
    {
      mensaje = eventoDivino( m );
      revisarFin = true;                          // Un desastre puede dejar a una sola especie
    }
    else if( t == '5' )
      desastresAuto = ( desastresAuto + 1 ) % 3;  // NO -> OCASIONALES -> FRECUENTES -> NO
    else if( t == '6' )
    {
      editarMundo( m, "EDITAR MUNDO: " + nombre );
      huboVida = false;                           // Tras editar, la competencia se vuelve a
      huboCompetencia = false;                    // calcular con el mundo que quedo
    }
    else if( t == '7' )
      mensaje = guardarPartida( m, nombre );
    else if( t == '8' )
      dentro = false;                             // Volver al menu principal
  }
}

// ===========================================================================
// 7. Programa principal
// ===========================================================================
int main( )
{
  srand( (unsigned) time( 0 ) );     // Semilla: hace que el azar cambie en cada ejecucion
#ifndef _WIN32
  setvbuf( stdin, NULL, _IONBF, 0 ); // Sin buffer: cin y las teclas sin Enter leen del mismo sitio
#endif
  activarAnsi( );                    // Colores en la consola (si la consola los soporta)
  atexit( restaurarTerminal );       // La terminal siempre queda normal al cerrar

  string aviso = "";                 // Mensaje para mostrar en el menu principal
  while( true )                      // Vuelve al menu al terminar cada simulacion
  {
    int op = pantallaInicio( aviso );
    aviso = "";
    if( op == 3 )                    // Salir
    {
      pintar( "Hasta luego!\n" );
      break;
    }

    if( op == 1 )                    // Nueva simulacion
    {
      pintar( "=== NUEVA SIMULACION ===\n\n" );
      int filas    = leerEnteroEnRango( "  Filas del tablero (3-20): ",    MIN_TAM, MAX_TAM );
      int columnas = leerEnteroEnRango( "  Columnas del tablero (3-20): ", MIN_TAM, MAX_TAM );
      string nombre = leerNombre( "  Nombre de la partida: " );
      Mundo m( filas, columnas );
      editarMundo( m, "COLOCA LAS ESPECIES" );   // El jugador arma el mundo inicial
      simular( m, nombre );
    }
    else                             // Cargar partida
    {
      pintar( "=== CARGAR PARTIDA ===\n\n" + textoRanuras( ) + "  0. Volver\n\n  Ranura: " );
      int s = leerOpcion( 0, MAX_RANURAS );
      if( s == 0 )
        continue;
      string nombre;
      Mundo * m = Mundo::cargar( rutaRanura( s ), nombre );
      if( m == NULL )
      {
        aviso = "No se pudo cargar esa ranura (esta vacia o danada).";
        continue;
      }
      simular( *m, nombre );
      delete m;
    }
  }

  return 0;
}
