#include <iostream>
#include <cstdlib>   // para datos al azar xd
#include <cstdio>    // setvbuf
#include <ctime>     // devolucion del tiempo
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
  #include <unistd.h>          // usleep, read, isatty
  #include <termios.h>         // modo "crudo" de la terminal (teclas sin Enter)
  #include <sys/select.h>      // saber si hay una tecla esperando
#endif

using namespace std;                 // Para escribir cout en vez de std::cout

// ===========================================================================
// Constantes del juego
// ===========================================================================
const int MIN_TAM          = 3;      // Tamano minimo del tablero (filas y columnas)
const int MAX_TAM          = 20;     // Tamano maximo del tablero
const int EDAD_ADULTA      = 4;      // A partir de esta edad el individuo se ve en MAYUSCULA
const int TURNOS_EVOLUCION = 20;     // Cada cuantos turnos vivos una especie evoluciona
const int MAX_NIVEL        = 5;      // Nivel maximo de cada gen
const int MAX_RANURAS      = 5;      // Cantidad de partidas que se pueden guardar

// [NUEVO] Balance del combate. Se cambian aqui y afectan a toda la simulacion.
const int PROB_ATAQUE_A    = 100;    // % de turnos en que A ataca si tiene un enemigo al lado
const int VICTORIA_A_VS_B  = 66;     // % base de que A gane cuando ataca a B (B se defiende)
const int CAPTURA_A_VS_C   = 100;    // % base de que A atrape a C cuando la ataca (si falla, C escapa)
const int MUERTE_A         = 7;      // % de morir de forma natural por turno (A: la mas mortal)
const int MUERTE_B         = 4;      //                                        (B: normal)
const int MUERTE_C         = 3;      //                                        (C: la que mas vive)
const int FERTIL_A         = 18;     // % de reproducirse por turno si hay pareja y hueco (A: normal)
const int FERTIL_B         = 18;     //                                                   (B: normal)
const int FERTIL_C         = 19;     //                                                   (C: la mas fertil)

// [NUEVO] Contenidos especiales de una celda (ademas de 0 = vacio y 1/2/3 = especies)
const int ABISMO = 4;                // Grieta abierta por un terremoto: nada vive ni nace aqui
const int FUEGO  = 5;                // Fuego encendido: quema a los vecinos y se apaga solo

// [NUEVO] Ajustes de los desastres naturales
const int FUEGO_DURACION     = 2;    // Turnos que dura una celda ardiendo
const int FUEGO_PROPAGACION  = 60;   // % de que el fuego salte a cada vecino con individuo, por turno
const int EPIDEMIA_LETALIDAD = 40;   // % de la especie mas numerosa que muere en una epidemia
const int PLAGA_LETALIDAD    = 30;   // % de individuos (de cualquier especie) que mueren en una plaga
const int AUTO_OCASIONAL     = 2;    // % de probabilidad por turno de un desastre al azar (ocasionales)
const int AUTO_FRECUENTE     = 6;    // % de probabilidad por turno de un desastre al azar (frecuentes)

// ===========================================================================
// Colores (codigos ANSI). Si la consola no los soporta, ansiActivo queda en false
// y todo se imprime en blanco y negro.
// ===========================================================================
bool ansiActivo = false;

// Color de un individuo: A verde, B rojo, C cian. Los adultos van en negrita (mas brillantes)
// y las celdas vacias en gris.
string colorDe( int especie, bool adulto )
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

string colorReset( )
{
  return ansiActivo ? "\033[0m" : "";
}

// Class Mundo - the board of the simulation
class Mundo
{
  private:
    int filas;                       // Numero de filas del tablero
    int columnas;                    // Numero de columnas del tablero
    int * celdas;                    // Puntero al arreglo dinamico: 0 = vacio, 1/2/3 = especie
    int * edad;                      // Edad de cada individuo (turnos que lleva vivo)
    int turno;                       // Turnos simulados hasta ahora
    int bendicion;                   // Turnos que le quedan a la bendicion (0 = sin bendicion)
    int turnosVivos[ 4 ];            // Turnos seguidos que lleva viva cada especie (1..3)
    int genes[ 4 ][ 3 ];             // Genes por especie: [0] resistencia, [1] fertilidad, [2] fuerza

    // Nombre de cada gen (para los avisos de evolucion)
    // [MODIFICADO] El tercer gen de C es "camuflaje" (antes C no tenia tercer gen util, asi que
    //              evolucionaba mas rapido que B y le ganaba aunque tuvieran los mismos numeros).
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
      int candidatos[ 3 ];
      int n = 0;
      for( int g = 0; g < 3; g++ )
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

  public:
    // Constructor                   // Se ejecuta solo al crear un Mundo
    Mundo( int f, int c )
    {
      filas = f;                     // Guarda las filas recibidas
      columnas = c;                  // Guarda las columnas recibidas
      celdas = new int[ filas * columnas ];    // Pide al heap filas*columnas enteros y guarda su direccion
      edad   = new int[ filas * columnas ];    // Un arreglo igual para las edades
      for( int k = 0; k < filas * columnas; k++ )    // Recorre todas las posiciones del arreglo
      {
        celdas[ k ] = 0;             // Cada celda empieza vacia
        edad[ k ] = 0;               // y sin edad
      }
      turno = 0;
      bendicion = 0;
      for( int e = 0; e < 4; e++ )
      {
        turnosVivos[ e ] = 0;
        for( int g = 0; g < 3; g++ )
          genes[ e ][ g ] = 0;       // Todas las especies empiezan sin mejoras
      }
    }
    // Destructor                    // Se ejecuta solo cuando el objeto desaparece
    ~Mundo( )
    {
      delete [ ] celdas;             // Devuelve la memoria al heap (con [ ] porque es un arreglo)
      delete [ ] edad;
    }

    int getFilas( ) const    { return filas; }
    int getColumnas( ) const { return columnas; }
    int getTurno( ) const    { return turno; }

    // Returns what is in cell (i, j)
    int obtenerCelda( int i, int j ) const    // const: promete no modificar el objeto
    { return celdas[ i * columnas + j ]; }    // Convierte (fila, columna) en una posicion del arreglo

    // [MODIFICADO] La edad solo vuelve a 0 si cambia la especie de la celda. Asi, pintar
    //              encima de un individuo de la misma especie no lo "rejuvenece".
    void ponerCelda( int i, int j, int especie )
    {
      int k = i * columnas + j;
      if( celdas[ k ] != especie )
        edad[ k ] = 0;
      celdas[ k ] = especie;         // Guarda la especie en esa posicion
    }

    // [NUEVO] Vacia todo el tablero (lo usa el editor con la tecla L)
    void vaciar( )
    {
      for( int k = 0; k < filas * columnas; k++ )
      {
        celdas[ k ] = 0;
        edad[ k ] = 0;
      }
    }

    // [MODIFICADO] Arma el tablero como texto. Minuscula = joven, MAYUSCULA = adulto.
    //              Si (ci, cj) es una celda valida, esa celda se marca como cursor
    //              (video inverso; sin colores se marca con un '<').
    string tablero( int ci = -1, int cj = -1 ) const
    {
      ostringstream s;
      for( int i = 0; i < filas; i++ )        // Recorre las filas, de arriba hacia abajo
      {
        for( int j = 0; j < columnas; j++ )   // Recorre las columnas de esa fila
        {
          int valor = obtenerCelda( i, j );   // Lee que hay en la celda (i, j)
          bool adulto = ( valor >= 1 && valor <= 3 && edad[ i * columnas + j ] >= EDAD_ADULTA );
          char ch;
          if( valor == 0 )
            ch = '.';                         // Vacia: punto
          else if( valor == ABISMO )
            ch = '#';                         // Grieta de un terremoto
          else if( valor == FUEGO )
            ch = '*';                         // Fuego
          else if( adulto )
            ch = (char)( 'A' + valor - 1 );   // Adulto: A, B o C
          else
            ch = (char)( 'a' + valor - 1 );   // Joven: a, b o c
          s << colorDe( valor, adulto );
          if( i == ci && j == cj )
          {
            if( ansiActivo )
              s << "\033[7m" << ch << ' ';    // Cursor: letra y espacio en video inverso
            else
              s << ch << '<';
          }
          else
            s << ch << ' ';                   // Letra + espacio
          s << colorReset( );
        }
        s << '\n';                            // Al terminar la fila, salta de linea
      }
      return s.str( );
    }

    // Counts how many neighbors of a species are around cell (i, j)
    int contarVecinos( int i, int j, int especie ) const
    {
      int cuenta = 0;                        // Contador de vecinos de esa especie
      for( int di = -1; di <= 1; di++ )      // Desplazamiento en filas: -1, 0, 1
      {
        for( int dj = -1; dj <= 1; dj++ )    // Desplazamiento en columnas: -1, 0, 1
        {
          if( di == 0 && dj == 0 )           // Esa es la propia celda, no cuenta
            continue;
          int ni = i + di;                   // Fila del vecino
          int nj = j + dj;                   // Columna del vecino
          if( ni < 0 || nj < 0 || ni >= filas || nj >= columnas )  // Fuera del tablero
            continue;
          if( obtenerCelda( ni, nj ) == especie )
            cuenta++;                        // Vecino de la misma especie
        }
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

    // [NUEVO] Cuantas de las 3 especies siguen vivas (tienen al menos un individuo)
    int especiesVivas( ) const
    {
      int n = 0;
      for( int e = 1; e <= 3; e++ )
        if( contarEspecie( e ) > 0 )
          n++;
      return n;
    }

    // [NUEVO] Numero (1, 2 o 3) de la unica especie que queda viva, o 0 si no hay
    //         exactamente una (hay varias, o ninguna).
    int unicaEspecieViva( ) const
    {
      if( especiesVivas( ) != 1 )
        return 0;
      for( int e = 1; e <= 3; e++ )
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
      p = p + 3 * genes[ especie ][ 1 ];
      if( bendicion > 0 )
        p = p + 10;                    // Bendicion divina: +10% de natalidad
      if( p > 90 )
        p = 90;
      return p;
    }

    // Probabilidad (en %) de que el atacante gane el combate contra el rival.
    // La fuerza del atacante la sube y la fuerza del rival (defensa) la baja.
    // C es pacifista: nunca gana un combate ni se defiende; lo unico que puede hacer es que
    // le cueste atraparla: tiene una probabilidad base de escapar y el gen de camuflaje
    // la mejora (-6% de captura por nivel, nunca por debajo de 40%).
    int probVictoria( int atacante, int rival ) const
    {
      if( rival == 3 )
      {
        int c = CAPTURA_A_VS_C - 6 * genes[ 3 ][ 2 ];
        if( c < 40 )
          c = 40;
        return c;
      }
      int p = VICTORIA_A_VS_B + 5 * genes[ atacante ][ 2 ] - 5 * genes[ rival ][ 2 ];
      if( p < 5 )
        p = 5;
      if( p > 95 )
        p = 95;
      return p;
    }

    // Advances the world one turn: combat, natural death, reproduction, aging, evolution.
    // Devuelve el aviso de evolucion de ese turno ("" si no hubo).
    string avanzarTurno( )
    {
      int total = filas * columnas;
      int * nuevo = new int[ total ];             // Copia del mundo donde escribimos los cambios
      int * edadNueva = new int[ total ];         // Copia de las edades
      for( int k = 0; k < total; k++ )
      {
        nuevo[ k ] = celdas[ k ];                 // La copia empieza igual al mundo actual
        edadNueva[ k ] = edad[ k ];
      }
      // --- [NUEVO] Fuego: cada celda ardiendo puede encender a los vecinos que tengan un
      //     individuo (los quema) y se apaga despues de FUEGO_DURACION turnos. Las celdas que
      //     se encienden en este turno empiezan a propagar recien en el siguiente.
      for( int k = 0; k < total; k++ )
      {
        if( celdas[ k ] != FUEGO )
          continue;
        int fi = k / columnas;
        int fj = k % columnas;
        for( int di = -1; di <= 1; di++ )
        {
          for( int dj = -1; dj <= 1; dj++ )
          {
            if( di == 0 && dj == 0 )
              continue;
            int ni = fi + di;
            int nj = fj + dj;
            if( ni < 0 || nj < 0 || ni >= filas || nj >= columnas )
              continue;
            int nidx = ni * columnas + nj;
            if( celdas[ nidx ] >= 1 && celdas[ nidx ] <= 3 && nuevo[ nidx ] == celdas[ nidx ]
                && rand( ) % 100 < FUEGO_PROPAGACION )
            {
              nuevo[ nidx ] = FUEGO;              // El individuo se quema y la celda arde
              edadNueva[ nidx ] = 0;
            }
          }
        }
        edadNueva[ k ]++;
        if( edadNueva[ k ] >= FUEGO_DURACION )
        {
          nuevo[ k ] = 0;                         // El fuego se apaga: queda vacia
          edadNueva[ k ] = 0;
        }
      }

      // [NUEVO] Las celdas se procesan en ORDEN AL AZAR (se baraja cada turno). Antes se
      //         recorrian siempre de arriba-izquierda a abajo-derecha y eso favorecia
      //         sistematicamente a quien empezaba en las ultimas celdas, sin importar la especie.
      int * orden = new int[ total ];
      for( int k = 0; k < total; k++ )
        orden[ k ] = k;
      for( int k = total - 1; k > 0; k-- )        // Barajar (Fisher-Yates)
      {
        int r = rand( ) % ( k + 1 );
        int tmp = orden[ k ];
        orden[ k ] = orden[ r ];
        orden[ r ] = tmp;
      }
      for( int o = 0; o < total; o++ )
      {
        int idx = orden[ o ];
        int i = idx / columnas;                   // Fila de esta celda
        int j = idx % columnas;                   // Columna de esta celda
        int especie = celdas[ idx ];              // Que individuo hay aqui
        if( especie < 1 || especie > 3 )
          continue;                               // Vacia, abismo o fuego: no es un individuo
        if( nuevo[ idx ] != especie )
          continue;                               // Lo mataron en combate este turno
        if( rand( ) % 100 < probMuerte( especie ) )   // Muere de forma natural?
        {
          nuevo[ idx ] = 0;                           // Se borra de la copia
          edadNueva[ idx ] = 0;
          continue;                                   // Un muerto no se reproduce
        }

        // --- Combate: solo A ataca; B se defiende y C es pacifista ---
        bool peleo = false;                       // A que ataca ese turno no se reproduce (cuesta crecer)
        if( especie == 1 && rand( ) % 100 < PROB_ATAQUE_A )
        {
          int ei[ 8 ];                          // Filas de los enemigos vecinos
          int ej[ 8 ];                          // Columnas de los enemigos vecinos
          int enemigos = 0;
          for( int di = -1; di <= 1; di++ )
          {
            for( int dj = -1; dj <= 1; dj++ )
            {
              if( di == 0 && dj == 0 )
                continue;
              int ni = i + di;
              int nj = j + dj;
              if( ni < 0 || nj < 0 || ni >= filas || nj >= columnas )
                continue;
              int nidx = ni * columnas + nj;
              // Enemigo = otra especie que sigue viva en la copia
              if( celdas[ nidx ] >= 1 && celdas[ nidx ] <= 3 && celdas[ nidx ] != especie && nuevo[ nidx ] == celdas[ nidx ] )
              {
                ei[ enemigos ] = ni;
                ej[ enemigos ] = nj;
                enemigos++;
              }
            }
          }
          if( enemigos > 0 )
          {
            int r = rand( ) % enemigos;         // Escoge un enemigo al azar
            int eidx = ei[ r ] * columnas + ej[ r ];
            peleo = true;
            if( rand( ) % 100 < probVictoria( especie, celdas[ eidx ] ) )
            {
              nuevo[ eidx ] = 0;                // Gana A: muere el rival
              edadNueva[ eidx ] = 0;
            }
            else if( celdas[ eidx ] != 3 )
            {
              nuevo[ idx ] = 0;                 // Gana B (se defendio): muere A
              edadNueva[ idx ] = 0;
              continue;
            }
            // Si el rival era C y escapo: C es pacifista, no le hace nada a A
          }
        }

        // --- Reproduccion ---
        if( !peleo && contarVecinos( i, j, especie ) > 0 && rand( ) % 100 < probReproduccion( especie ) )
        {
          int vi[ 8 ];                          // Filas de los huecos libres
          int vj[ 8 ];                          // Columnas de los huecos libres
          int libres = 0;                       // Cantidad de huecos libres
          for( int di = -1; di <= 1; di++ )
          {
            for( int dj = -1; dj <= 1; dj++ )
            {
              if( di == 0 && dj == 0 )
                continue;
              int ni = i + di;
              int nj = j + dj;
              if( ni < 0 || nj < 0 || ni >= filas || nj >= columnas )
                continue;
              if( nuevo[ ni * columnas + nj ] == 0 )   // Hueco libre en la copia
              {
                vi[ libres ] = ni;
                vj[ libres ] = nj;
                libres++;
              }
            }
          }
          if( libres > 0 )                      // Si no hay donde poner al hijo, no nace
          {
            int elegido = rand( ) % libres;     // Escoge un hueco al azar
            int cidx = vi[ elegido ] * columnas + vj[ elegido ];
            nuevo[ cidx ] = especie;            // Nace el hijo
            edadNueva[ cidx ] = 0;
          }
        }

        // --- Envejecimiento ---
        edadNueva[ idx ]++;
      }
      delete [ ] orden;
      delete [ ] celdas;                          // Libera el arreglo viejo
      delete [ ] edad;
      celdas = nuevo;                             // Ahora el mundo apunta a la copia nueva
      edad = edadNueva;
      turno++;
      if( bendicion > 0 )
        bendicion--;                              // La bendicion se va gastando

      // --- Evolucion: cada TURNOS_EVOLUCION turnos viva, la especie mejora un gen ---
      string aviso = "";
      for( int e = 1; e <= 3; e++ )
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

    // Evento divino: plaga. Cada individuo muere con 30% de probabilidad.
    // Devuelve cuantos murieron.
    int plaga( )
    {
      int muertos = 0;
      for( int k = 0; k < filas * columnas; k++ )
      {
        if( celdas[ k ] >= 1 && celdas[ k ] <= 3 && rand( ) % 100 < PLAGA_LETALIDAD )
        {
          celdas[ k ] = 0;
          edad[ k ] = 0;
          muertos++;
        }
      }
      return muertos;
    }

    // Evento divino: bendicion. +10% de natalidad durante 10 turnos.
    void bendecir( )
    { bendicion = 10; }

    // ===================================================================
    // [NUEVO] Desastres naturales. Cada uno devuelve cuantos individuos murieron
    // (el incendio es distinto: devuelve 1 si prendio, y despues se propaga solo).
    // ===================================================================

    // Cuantos individuos (de cualquier especie) hay en el tablero
    int totalIndividuos( ) const
    { return contarEspecie( 1 ) + contarEspecie( 2 ) + contarEspecie( 3 ); }

    // Convierte una celda en grieta (abismo): mata lo que hubiera y ya nada vive ahi
    void abrirGrieta( int i, int j )
    {
      celdas[ i * columnas + j ] = ABISMO;
      edad[ i * columnas + j ] = 0;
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
          int k = i * columnas + j;
          if( di * di + dj * dj <= radio * radio && celdas[ k ] != ABISMO )
          {
            celdas[ k ] = 0;                      // Los individuos y el fuego desaparecen
            edad[ k ] = 0;
          }
        }
      }
      return antes - totalIndividuos( );
    }

    // Incendio: prende fuego a un individuo al azar. Desde ahi se propaga solo, turno a turno
    // (ver avanzarTurno). Devuelve 1 si prendio o 0 si no habia a quien quemar.
    int incendio( )
    {
      int cuantos = totalIndividuos( );
      if( cuantos == 0 )
        return 0;
      int elegido = rand( ) % cuantos;
      for( int k = 0; k < filas * columnas; k++ )
      {
        if( celdas[ k ] >= 1 && celdas[ k ] <= 3 )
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
          int k = i * columnas + j;
          if( pos >= inicio && pos < inicio + ancho && celdas[ k ] != ABISMO )
          {
            celdas[ k ] = 0;
            edad[ k ] = 0;
          }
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
      for( int e = 1; e <= 3; e++ )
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
          celdas[ k ] = 0;
          edad[ k ] = 0;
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
      for( int e = 1; e <= 3; e++ )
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
      f << "ECOSISTEMA 1" << endl;                // Cabecera para reconocer el formato
      f << nombre << endl;
      f << filas << ' ' << columnas << ' ' << turno << ' ' << bendicion << endl;
      for( int e = 1; e <= 3; e++ )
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
      if( cabecera != "ECOSISTEMA 1" )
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
      for( int e = 1; e <= 3; e++ )
      {
        if( !( f >> m->turnosVivos[ e ] >> m->genes[ e ][ 0 ] >> m->genes[ e ][ 1 ] >> m->genes[ e ][ 2 ] )
            || m->turnosVivos[ e ] < 0 )
        {
          delete m;
          return NULL;
        }
        for( int g = 0; g < 3; g++ )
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
// [NUEVO] Terminal: colores, teclas sin Enter, pausas y "pintar" una pantalla.
// ===========================================================================

// Codigos de las teclas especiales que devuelve leerTecla()
const int TECLA_ARRIBA = 1001;
const int TECLA_ABAJO  = 1002;
const int TECLA_IZQ    = 1003;
const int TECLA_DER    = 1004;
const int TECLA_SUPR   = 1005;

bool crudoActivo = false;            // true mientras la terminal esta en modo "crudo"
#ifndef _WIN32
termios terminalOriginal;            // Configuracion de la terminal antes de pasar a crudo
#endif

// Modo crudo: las teclas llegan al instante (sin Enter) y no se escriben en pantalla.
// En Windows _getch() ya funciona asi, por eso ahi no hace nada.
void modoCrudo( bool activar )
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

#ifndef _WIN32
// Hay una tecla esperando? Espera como maximo ms milisegundos.
bool hayEntrada( int ms )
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
int leerTecla( )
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
  bool propio = !crudoActivo;                     // Si nadie activo el modo crudo, lo hago yo
  if( propio )
    modoCrudo( true );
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
  if( propio )
    modoCrudo( false );
  return tecla;
#endif
}

// [NUEVO] Espera una tecla como maximo ms milisegundos. Devuelve la tecla, o -1 si paso el
//         tiempo sin que se pulsara ninguna. Es lo que hace que la simulacion avance sola
//         y a la vez responda al instante cuando el jugador pulsa algo.
int esperarTecla( int ms )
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
void activarAnsi( )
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

// Dibuja una pantalla completa SIEMPRE desde la esquina de arriba a la izquierda,
// pisando lo que habia. Asi nada se desplaza hacia abajo: cada pantalla reemplaza a la anterior.
void pintar( const string & cuadro )
{
  if( ansiActivo )
  {
    string con = "\033[H";                        // Cursor arriba a la izquierda (sin borrar)
    for( size_t k = 0; k < cuadro.size( ); k++ )
    {
      if( cuadro[ k ] == '\n' )
        con += "\033[K";                          // Borra lo que sobre de la linea anterior
      con += cuadro[ k ];
    }
    con += "\033[K\033[J";                        // Borra lo que sobre al final y debajo
    cout << con << flush;
  }
  else
  {
#ifdef _WIN32
    system( "cls" );                              // Sin ANSI: se borra todo en cada pantalla
    cout << cuadro << flush;
#else
    cout << cuadro << endl;                       // Sin terminal (por ejemplo, una prueba)
#endif
  }
}

// Quita los saltos de linea del final de un texto
string quitarSaltos( string s )
{
  while( !s.empty( ) && s[ s.size( ) - 1 ] == '\n' )
    s.erase( s.size( ) - 1 );
  return s;
}

// Devuelve las ultimas k lineas de un texto (para mostrar los ultimos avisos de evolucion)
string ultimasLineas( const string & texto, int k )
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
// Lectura de datos
// ===========================================================================

// Lee un entero por teclado (con Enter) y no devuelve hasta que este dentro de [minv, maxv].
// [MODIFICADO] Si el valor es invalido, el aviso aparece en la misma linea del prompt en vez
//              de agregar lineas nuevas hacia abajo.
// Si se acaba la entrada (EOF / Ctrl+Z / Ctrl+D) corta el programa en vez de quedarse
// en un bucle infinito.
int leerEnteroEnRango( const string & prompt, int minv, int maxv )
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

// [NUEVO] Elige una opcion de un menu con UNA tecla (sin Enter). Solo acepta digitos
//         entre minv y maxv; cualquier otra tecla se ignora.
int leerOpcion( int minv, int maxv )
{
  bool propio = !crudoActivo;        // Si la simulacion ya lo activo, no lo apago al salir
  modoCrudo( true );
  int v;
  while( true )
  {
    int t = leerTecla( );
    if( t >= '0' + minv && t <= '0' + maxv )
    {
      v = t - '0';
      break;
    }
  }
  if( propio )
    modoCrudo( false );
  return v;
}

// Pide el nombre de la partida (maximo 31 caracteres)
string leerNombre( const string & prompt )
{
  string n;
  cout << prompt << flush;
  if( !getline( cin, n ) )
    exit( 0 );                                    // Se acabo la entrada
  if( n.empty( ) )
    n = "Partida";
  if( n.size( ) > 31 )
    n = n.substr( 0, 31 );
  return n;
}

// Nombre del archivo de cada ranura: partida1.sav, partida2.sav, ...
string rutaRanura( int s )
{
  return string( "partida" ) + (char)( '0' + s ) + ".sav";
}

// Lee solo el nombre y el tamano de una partida guardada (para listarlas).
bool leerResumen( const string & ruta, string & nombre, int & f, int & c )
{
  ifstream arch( ruta.c_str( ) );
  if( !arch )
    return false;
  string cabecera;
  getline( arch, cabecera );
  if( cabecera != "ECOSISTEMA 1" )
    return false;
  getline( arch, nombre );
  return ( arch >> f >> c ) ? true : false;
}

// Las ranuras de guardado con su nombre o "(vacia)", como texto
string textoRanuras( )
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
// Pantallas
// ===========================================================================

// Pantalla de inicio. Devuelve 1 (nueva simulacion), 2 (cargar partida) o 3 (salir).
// mensaje: aviso opcional que se muestra al final (por ejemplo, "No se pudo cargar...").
int pantallaInicio( const string & mensaje )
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
string nombrePincel( int pincel )
{
  if( pincel == 0 )
    return "borrar";
  return colorDe( pincel, true ) + string( 1, (char)( 'A' + pincel - 1 ) ) + colorReset( );
}

// [NUEVO] Editor con cursor. Reemplaza al antiguo "Especie / Fila / Columna": ahora te
//         mueves por el tablero y pones la especie justo donde esta el cursor.
//
//   Flechas o WASD : mover el cursor
//   1 / 2 / 3      : poner A / B / C en el cursor (y quedan como pincel)
//   0              : borrar en el cursor (y el pincel pasa a ser "borrar")
//   Espacio        : poner el pincel actual
//   Supr           : borrar en el cursor sin cambiar el pincel
//   P              : modo pintar: al mover el cursor se pinta con el pincel
//   L (dos veces)  : limpiar todo el tablero
//   Enter o Esc    : terminar
void editarMundo( Mundo & m, const string & titulo )
{
  int ci = 0;                        // Fila del cursor
  int cj = 0;                        // Columna del cursor
  int pincel = 1;                    // Que se pone con Espacio (0 = borrar)
  bool pintando = false;             // Modo pintar
  bool pidioLimpiar = false;         // Ya pulso L una vez?
  bool editando = true;
  bool propio = !crudoActivo;        // Si la simulacion ya lo activo, no lo apago al salir
  modoCrudo( true );
  while( editando )
  {
    ostringstream f;
    f << "=== " << titulo << " ===" << '\n';
    f << m.tablero( ci, cj ) << '\n';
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
  if( propio )
    modoCrudo( false );
}

// [NUEVO] "1 individuo" / "5 individuos"
string individuos( int n )
{
  ostringstream r;
  r << n << ( n == 1 ? " individuo" : " individuos" );
  return r.str( );
}

// [NUEVO] Aplica el desastre numero n (1 a 6) y devuelve el mensaje con lo que paso.
//         1 terremoto, 2 meteorito, 3 incendio, 4 inundacion, 5 epidemia, 6 plaga.
string aplicarDesastre( Mundo & m, int n )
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

// [NUEVO] Un desastre al azar entre los 6 (lo usa el modo "desastres al azar")
string desastreAlAzar( Mundo & m )
{
  return aplicarDesastre( m, 1 + rand( ) % 6 );
}

// [MODIFICADO] Menu de desastres y eventos divinos (manual). Devuelve el mensaje con lo que
//              paso ("" si no hizo nada).
string eventoDivino( Mundo & m )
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
  f << "  7. Bendicion   (+10% de natalidad durante 10 turnos)" << '\n' << '\n';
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
string guardarPartida( const Mundo & m, const string & nombre )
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

// [NUEVO] Pantalla de resultado: se muestra cuando la partida termina. Dice quien gano (o
//         que hubo extincion total), el tablero final y los datos de cada especie, y deja
//         guardar la partida o volver al menu.
//         ganadora: 1, 2 o 3 si gano esa especie; 0 si todas se extinguieron.
void pantallaResultado( const Mundo & m, const string & nombre, int ganadora )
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
    f << m.tablero( ) << '\n';
    f << m.estadoTexto( ) << '\n';
    f << "  1. Guardar partida" << '\n';
    f << "  2. Volver al menu"  << '\n';
    f << '\n' << mensaje;
    pintar( f.str( ) );

    if( leerOpcion( 1, 2 ) == 2 )
      break;
    mensaje = guardarPartida( m, nombre );
  }
}

// Velocidades de la simulacion: milisegundos que dura cada turno en cada nivel (1 = la mas lenta)
const int NIVELES_VEL = 8;
const int MS_NIVEL[ NIVELES_VEL ] = { 1000, 700, 500, 350, 200, 120, 60, 30 };
const int NIVEL_INICIAL = 4;

// "Velocidad: [####----] 4/8 (350 ms por turno)   AVANZANDO"
string textoVelocidad( int nivel, bool pausado )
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

// [NUEVO] Texto del modo de desastres al azar (0 = apagado, 1 = ocasionales, 2 = frecuentes)
string textoDesastres( int modo )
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
void simular( Mundo & m, const string & nombre )
{
  int nivel = NIVEL_INICIAL;         // Nivel de velocidad actual (1..NIVELES_VEL)
  bool pausado = false;
  int desastresAuto = 0;             // [NUEVO] 0 = solo manuales, 1 = al azar ocasionales, 2 = frecuentes
  string mensaje = "";               // Resultado de la ultima accion (desastre, guardado...)
  string historial = "";             // Ultimos avisos de evolucion
  bool huboVida = false;             // Alguna vez hubo individuos en esta partida
  bool huboCompetencia = false;      // Alguna vez hubo 2 o mas especies a la vez
  bool revisarFin = false;           // Solo se mira si termino despues de un turno o un evento
  bool dentro = true;
  modoCrudo( true );                 // Teclas al instante y sin que se escriban en pantalla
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
    ostringstream f;
    f << "=== " << nombre << " ===" << '\n';
    f << m.tablero( ) << '\n';
    f << m.estadoTexto( ) << '\n';
    f << textoVelocidad( nivel, pausado ) << '\n';
    f << textoDesastres( desastresAuto ) << '\n';
    if( huboCompetencia )
      f << "Objetivo: que quede una sola especie viva." << '\n';
    else
      f << "Aviso: sin dos especies no hay ganador. Agrega otra en Editar mundo." << '\n';
    f << "Leyenda: " << colorDe( 0, false ) << "." << colorReset( ) << " vacio   "
      << colorDe( ABISMO, false ) << "#" << colorReset( ) << " grieta   "
      << colorDe( FUEGO, false ) << "*" << colorReset( ) << " fuego" << '\n';
    f << '\n';
    f << "  1. Pausar / Reanudar"             << '\n';
    f << "  2. Aumentar velocidad   (+)"      << '\n';
    f << "  3. Disminuir velocidad  (-)"      << '\n';
    f << "  4. Desastres y eventos divinos"   << '\n';
    f << "  5. Desastres al azar: " << ( desastresAuto == 0 ? "NO" : desastresAuto == 1 ? "OCASIONALES" : "FRECUENTES" )
      << "  (pulsa para cambiar)" << '\n';
    f << "  6. Editar mundo"                  << '\n';
    f << "  7. Guardar partida"               << '\n';
    f << "  8. Volver al menu"                << '\n';
    f << '\n' << mensaje << '\n';
    f << quitarSaltos( ultimasLineas( historial, 3 ) );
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
  modoCrudo( false );
}

// Main function
int main( )
{
  srand( (unsigned) time( 0 ) );     // Semilla: hace que el azar cambie en cada ejecucion
#ifndef _WIN32
  setvbuf( stdin, NULL, _IONBF, 0 ); // Sin buffer: cin y las teclas sin Enter leen del mismo sitio
#endif
  activarAnsi( );                    // Colores en la consola (si la consola los soporta)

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
