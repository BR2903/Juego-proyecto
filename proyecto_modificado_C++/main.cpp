#include <iostream>
#include <cstdlib>   // para datos al azar xd
#include <ctime>     // devolucion del tiempo
#include <iomanip>   // setw para alinear el tablero con indices
#include <limits>    // limpiar el buffer de cin en lecturas invalidas
#include <string>    // prompts, nombres de partida y avisos
#include <fstream>   // [NUEVO] guardar y cargar partidas en archivos
#include <sstream>   // [NUEVO] armar los avisos de evolucion y los cuadros de la animacion

// [NUEVO] Partes que dependen del sistema: pausas entre cuadros, detectar una tecla y
//         activar los colores en la consola de Windows.
#ifdef _WIN32
  #define NOMINMAX             // evita que windows.h rompa numeric_limits<...>::max()
  #define WIN32_LEAN_AND_MEAN
  #include <windows.h>         // Sleep y modo de consola
  #include <conio.h>           // _kbhit / _getch: detener la animacion con una tecla
  #ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
    #define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
  #endif
#else
  #include <unistd.h>          // usleep e isatty
#endif

using namespace std;                 // Para escribir cout en vez de std::cout

// ===========================================================================
// [NUEVO] Constantes del juego
// ===========================================================================
const int MIN_TAM          = 3;      // Tamano minimo del tablero (filas y columnas)
const int MAX_TAM          = 20;     // Tamano maximo del tablero
const int EDAD_ADULTA      = 4;      // A partir de esta edad el individuo se ve en MAYUSCULA
const int TURNOS_EVOLUCION = 20;     // Cada cuantos turnos vivos una especie evoluciona
const int MAX_NIVEL        = 5;      // Nivel maximo de cada gen
const int MAX_RANURAS      = 5;      // Cantidad de partidas que se pueden guardar

// ===========================================================================
// [NUEVO] Colores (codigos ANSI). Si la consola no los soporta, ansiActivo queda en false
//         y todo se imprime en blanco y negro como antes.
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
    int * edad;                      // [NUEVO] Edad de cada individuo (turnos que lleva vivo)
    int turno;                       // [NUEVO] Turnos simulados hasta ahora
    int bendicion;                   // [NUEVO] Turnos que le quedan a la bendicion (0 = sin bendicion)
    int turnosVivos[ 4 ];            // [NUEVO] Turnos seguidos que lleva viva cada especie (1..3)
    int genes[ 4 ][ 3 ];             // [NUEVO] Genes por especie: [0] resistencia, [1] fertilidad, [2] fuerza

    // [NUEVO] Nombre de cada gen (para los avisos de evolucion)
    static const char * nombreGen( int g )
    {
      if( g == 0 )      return "resistencia (muere menos)";
      else if( g == 1 ) return "fertilidad (se reproduce mas)";
      else              return "fuerza (gana mas combates)";
    }

    // [NUEVO] Sube un nivel de un gen al azar de la especie. Devuelve el aviso (o "" si ya
    //         tiene todos los genes al maximo). C es pacifista: no gana combates, asi que
    //         su gen de fuerza no se puede mejorar.
    string mutar( int especie )
    {
      int candidatos[ 3 ];
      int n = 0;
      for( int g = 0; g < 3; g++ )
      {
        if( g == 2 && especie == 3 )
          continue;
        if( genes[ especie ][ g ] < MAX_NIVEL )
          candidatos[ n++ ] = g;
      }
      if( n == 0 )
        return "";
      int g = candidatos[ rand( ) % n ];
      genes[ especie ][ g ]++;
      ostringstream aviso;
      aviso << "  >> [Turno " << turno << "] La especie " << (char)( 'A' + especie - 1 )
            << " evoluciono: " << nombreGen( g )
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
      edad   = new int[ filas * columnas ];    // [NUEVO] Un arreglo igual para las edades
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

    // [MODIFICADO] Al poner o borrar un individuo su edad vuelve a 0
    void ponerCelda( int i, int j, int especie )
    {
      celdas[ i * columnas + j ] = especie;   // Guarda la especie en esa posicion
      edad[ i * columnas + j ] = 0;
    }

    // Prints the world on the screen
    // Minuscula = joven, MAYUSCULA = adulto (edad >= EDAD_ADULTA)
    // [MODIFICADO] Ahora el tablero se arma primero como texto (tablero) y despues se
    //              imprime de una sola vez (mostrar). Asi la animacion puede dibujar cada
    //              cuadro de golpe y no parpadea. Ademas cada especie sale con su color.
    string tablero( bool conIndices = false ) const
    {
      ostringstream s;
      if( conIndices )                        // Encabezado con el numero de cada columna
      {
        s << "    ";                          // Hueco para la etiqueta de fila
        for( int j = 0; j < columnas; j++ )
          s << setw( 3 ) << j;
        s << '\n';
      }
      for( int i = 0; i < filas; i++ )        // Recorre las filas, de arriba hacia abajo
      {
        if( conIndices )
          s << setw( 4 ) << i;                // Etiqueta de la fila a la izquierda
        for( int j = 0; j < columnas; j++ )   // Recorre las columnas de esa fila
        {
          int valor = obtenerCelda( i, j );   // Lee que hay en la celda (i, j)
          bool adulto = ( valor != 0 && edad[ i * columnas + j ] >= EDAD_ADULTA );
          char ch;
          if( valor == 0 )
            ch = '.';                         // Vacia: punto
          else if( adulto )
            ch = (char)( 'A' + valor - 1 );   // Adulto: A, B o C
          else
            ch = (char)( 'a' + valor - 1 );   // Joven: a, b o c
          s << colorDe( valor, adulto );
          if( conIndices )
            s << setw( 3 ) << ch;             // Alineado con el encabezado
          else
            s << ch << ' ';                   // Formato original: letra + espacio
          s << colorReset( );
        }
        s << '\n';                            // Al terminar la fila, salta de linea
      }
      return s.str( );
    }

    void mostrar( bool conIndices = false ) const
    { cout << tablero( conIndices ); }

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

    // [NUEVO] Cuantos individuos de una especie hay en el tablero
    int contarEspecie( int especie ) const
    {
      int n = 0;
      for( int k = 0; k < filas * columnas; k++ )
        if( celdas[ k ] == especie )
          n++;
      return n;
    }

    // [MODIFICADO] Probabilidad (en %) de morir de forma natural en un turno.
    //              El gen de resistencia la baja, pero nunca por debajo de 1%.
    int probMuerte( int especie ) const
    {
      int base;
      if( especie == 1 )
        base = 7;                      // A: la mas mortal
      else if( especie == 2 )
        base = 4;                      // B: normal
      else
        base = 2;                      // C: la que mas vive
      base = base - genes[ especie ][ 0 ];
      if( base < 1 )
        base = 1;
      return base;
    }

    // [NUEVO] Probabilidad (en %) de reproducirse en un turno si hay pareja y hueco.
    //         El gen de fertilidad y la bendicion la suben.
    int probReproduccion( int especie ) const
    {
      int p;
      if( especie == 1 )
        p = 18;                        // A: normal
      else if( especie == 2 )
        p = 15;                        // B: normal
      else
        p = 24;                        // C: pacifista pero se reproduce mas
      p = p + 3 * genes[ especie ][ 1 ];
      if( bendicion > 0 )
        p = p + 10;                    // Bendicion divina: +10% de natalidad
      if( p > 90 )
        p = 90;
      return p;
    }

    // [NUEVO] Probabilidad (en %) de que el atacante gane el combate contra el rival.
    //         La fuerza del atacante la sube y la fuerza del rival (defensa) la baja.
    //         C es pacifista: nunca se defiende con exito.
    int probVictoria( int atacante, int rival ) const
    {
      if( rival == 3 )
        return 100;
      int p = 70 + 5 * genes[ atacante ][ 2 ] - 5 * genes[ rival ][ 2 ];
      if( p < 5 )
        p = 5;
      if( p > 95 )
        p = 95;
      return p;
    }

    // Advances the world one turn: combat, natural death, reproduction, aging, evolution.
    // [MODIFICADO] Ahora devuelve el aviso de evolucion de ese turno ("" si no hubo).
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
      for( int i = 0; i < filas; i++ )
      {
        for( int j = 0; j < columnas; j++ )
        {
          int idx = i * columnas + j;
          int especie = celdas[ idx ];            // Que individuo hay aqui
          if( especie == 0 )
            continue;                               // Celda vacia: nada que hacer
          if( nuevo[ idx ] != especie )
            continue;                               // Lo mataron en combate este turno
          if( rand( ) % 100 < probMuerte( especie ) )   // Muere de forma natural?
          {
            nuevo[ idx ] = 0;                           // Se borra de la copia
            edadNueva[ idx ] = 0;
            continue;                                   // Un muerto no se reproduce
          }

          // --- Combate: solo A ataca; B se defiende y C es pacifista ---
          if( especie == 1 )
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
                if( celdas[ nidx ] != 0 && celdas[ nidx ] != especie && nuevo[ nidx ] == celdas[ nidx ] )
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
              if( rand( ) % 100 < probVictoria( especie, celdas[ eidx ] ) )
              {
                nuevo[ eidx ] = 0;                // Gana A: muere el rival
                edadNueva[ eidx ] = 0;
              }
              else
              {
                nuevo[ idx ] = 0;                 // Gana el rival: muere A
                edadNueva[ idx ] = 0;
                continue;
              }
            }
          }

          // --- Reproduccion ---
          if( contarVecinos( i, j, especie ) > 0 && rand( ) % 100 < probReproduccion( especie ) )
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
      }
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

    // [NUEVO] Evento divino: plaga. Cada individuo muere con 30% de probabilidad.
    //         Devuelve cuantos murieron.
    int plaga( )
    {
      int muertos = 0;
      for( int k = 0; k < filas * columnas; k++ )
      {
        if( celdas[ k ] != 0 && rand( ) % 100 < 30 )
        {
          celdas[ k ] = 0;
          edad[ k ] = 0;
          muertos++;
        }
      }
      return muertos;
    }

    // [NUEVO] Evento divino: bendicion. +10% de natalidad durante 10 turnos.
    void bendecir( )
    { bendicion = 10; }

    // [NUEVO] Imprime turno, poblacion y genes de cada especie
    // [MODIFICADO] Igual que el tablero: se arma como texto (estadoTexto) y luego se imprime.
    string estadoTexto( ) const
    {
      ostringstream s;
      s << "Turno " << turno << "  |  Poblacion: "
        << colorDe( 1, true ) << "A=" << contarEspecie( 1 ) << colorReset( ) << "  "
        << colorDe( 2, true ) << "B=" << contarEspecie( 2 ) << colorReset( ) << "  "
        << colorDe( 3, true ) << "C=" << contarEspecie( 3 ) << colorReset( ) << '\n';
      if( bendicion > 0 )
        s << "Bendicion activa: " << bendicion << " turnos" << '\n';
      s << "Genes (nivel 0-" << MAX_NIVEL << "):" << '\n';
      for( int e = 1; e <= 3; e++ )
        s << "  " << colorDe( e, true ) << (char)( 'A' + e - 1 ) << colorReset( )
          << ":  resistencia " << genes[ e ][ 0 ]
          << "   fertilidad " << genes[ e ][ 1 ]
          << "   fuerza " << genes[ e ][ 2 ] << '\n';
      return s.str( );
    }

    void mostrarEstado( ) const
    { cout << estadoTexto( ); }

    // [NUEVO] Guarda el mundo completo (tablero, edades, genes, turno) en un archivo de texto.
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

    // [NUEVO] Lee un mundo guardado. Devuelve un Mundo nuevo (quien lo reciba debe hacerle
    //         delete) o NULL si el archivo no existe o esta danado.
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
        if( !( f >> v ) || v < 0 || v > 3 )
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
// Funciones de interaccion (fuera de la clase).
// ===========================================================================

// Lee un entero por teclado y no devuelve hasta que este dentro de [minv, maxv].
// Si el usuario escribe basura (una letra, por ejemplo) limpia el buffer y vuelve a pedir.
// Si se acaba la entrada (EOF / Ctrl+Z / Ctrl+D) corta el programa en vez de quedarse
// en un bucle infinito.
// [MODIFICADO] Al leer bien un numero descarta el resto de la linea, asi un getline
//              posterior (el nombre de la partida) no se encuentra con un Enter pendiente.
int leerEnteroEnRango( const string & prompt, int minv, int maxv )
{
  int v;
  while( true )
  {
    cout << prompt;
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
    cout << "Valor invalido. Debe estar entre " << minv << " y " << maxv << "." << endl;
  }
}

// [NUEVO] Pide el nombre de la partida (maximo 31 caracteres)
string leerNombre( )
{
  string n;
  cout << "\nNombre de la partida: ";
  if( !getline( cin, n ) )
    exit( 0 );                                    // Se acabo la entrada
  if( n.empty( ) )
    n = "Partida";
  if( n.size( ) > 31 )
    n = n.substr( 0, 31 );
  return n;
}

// [NUEVO] Nombre del archivo de cada ranura: partida1.sav, partida2.sav, ...
string rutaRanura( int s )
{
  return string( "partida" ) + (char)( '0' + s ) + ".sav";
}

// [NUEVO] Lee solo el nombre y el tamano de una partida guardada (para listarlas).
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

// [NUEVO] Muestra las ranuras de guardado con su nombre o "(vacia)"
void listarRanuras( )
{
  for( int s = 1; s <= MAX_RANURAS; s++ )
  {
    string nombre;
    int f, c;
    cout << "  " << s << ". ";
    if( leerResumen( rutaRanura( s ), nombre, f, c ) )
      cout << nombre << " (" << f << "x" << c << ")" << endl;
    else
      cout << "(vacia)" << endl;
  }
}

// Pantalla de inicio: muestra el titulo, la leyenda de especies y el menu.
// Devuelve 1 (nueva simulacion), 2 (cargar partida) o 3 (salir).
int pantallaInicio( )
{
  cout << endl;
  cout << "========================================" << endl;
  cout << "        SIMULADOR DE ECOSISTEMA"          << endl;
  cout << "========================================" << endl;
  cout << "  Especies:  A = 1    B = 2    C = 3"     << endl;
  cout << "  minuscula = joven   MAYUSCULA = adulto" << endl;
  cout << "----------------------------------------" << endl;
  cout << "  1. Nueva simulacion"                    << endl;
  cout << "  2. Cargar partida"                      << endl;
  cout << "  3. Salir"                               << endl;
  cout << "----------------------------------------" << endl;
  return leerEnteroEnRango( "  Opcion: ", 1, 3 );
}

// Fase de colocacion: el jugador pone las especies donde quiera.
// Repite: muestra el tablero con coordenadas, pregunta especie y celda, y la coloca.
// Termina cuando el jugador escribe -1.
void colocarEspecies( Mundo & m )
{
  cout << endl << "Coloca las especies en el tablero." << endl;
  while( true )
  {
    cout << endl;
    m.mostrar( true );                            // Tablero con numeros de fila/columna
    int especie = leerEnteroEnRango(
      "\nEspecie (1=A, 2=B, 3=C, 0=borrar, -1=listo): ", -1, 3 );
    if( especie == -1 )
      break;                                      // El jugador termino de colocar
    int i = leerEnteroEnRango( "  Fila: ",    0, m.getFilas( )    - 1 );
    int j = leerEnteroEnRango( "  Columna: ", 0, m.getColumnas( ) - 1 );
    m.ponerCelda( i, j, especie );                // 0 borra, 1/2/3 coloca especie
  }
}

// ===========================================================================
// [NUEVO] Animacion
// ===========================================================================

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

// Pausa entre cuadro y cuadro (milisegundos)
void pausa( int ms )
{
#ifdef _WIN32
  Sleep( ms );
#else
  usleep( ms * 1000 );
#endif
}

// En Windows permite detener la animacion pulsando cualquier tecla.
bool teclaPulsada( )
{
#ifdef _WIN32
  if( _kbhit( ) )
  {
    _getch( );
    return true;
  }
#endif
  return false;
}

// Borra la pantalla y deja el cursor arriba a la izquierda
void limpiarPantalla( )
{
  if( ansiActivo )
    cout << "\033[2J\033[H" << flush;
  else
  {
#ifdef _WIN32
    system( "cls" );
#else
    system( "clear" );
#endif
  }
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

// Avanza n turnos mostrando cada uno: el tablero se redibuja siempre en el mismo lugar de
// la pantalla, con una pausa de ms milisegundos entre turnos.
void animarTurnos( Mundo & m, int n, int ms, const string & nombre )
{
  string historial = "";                          // Avisos de evolucion acumulados
  limpiarPantalla( );
  for( int t = 0; t < n; t++ )
  {
    historial += m.avanzarTurno( );

    ostringstream f;                              // El cuadro completo, armado como texto
    f << "=== " << nombre << " ===   simulando " << ( t + 1 ) << "/" << n << '\n';
    f << m.tablero( ) << '\n';
    f << m.estadoTexto( );
    if( !historial.empty( ) )
      f << '\n' << ultimasLineas( historial, 5 );
#ifdef _WIN32
    f << '\n' << "(pulsa una tecla para detener)" << '\n';
#endif
    string cuadro = f.str( );

    if( ansiActivo )
    {
      string con = "\033[H";                      // Cursor arriba a la izquierda (sin borrar)
      for( size_t k = 0; k < cuadro.size( ); k++ )
      {
        if( cuadro[ k ] == '\n' )
          con += "\033[K";                        // Borra lo que sobre de la linea anterior
        con += cuadro[ k ];
      }
      con += "\033[J";                            // Borra lo que sobre debajo del cuadro
      cout << con << flush;
    }
    else
    {
      limpiarPantalla( );                         // Sin ANSI: se borra todo en cada cuadro
      cout << cuadro << flush;
    }

    if( t < n - 1 )
    {
      pausa( ms );
      if( teclaPulsada( ) )
        break;                                    // El jugador detuvo la animacion
    }
  }
}

// [NUEVO] Menu de eventos divinos
void eventoDivino( Mundo & m )
{
  cout << endl << "--- EVENTO DIVINO ---" << endl;
  cout << "  1. Plaga (mata ~30% de los individuos al azar)" << endl;
  cout << "  2. Bendicion (+10% de natalidad durante 10 turnos)" << endl;
  cout << "  3. Volver" << endl;
  int op = leerEnteroEnRango( "  Opcion: ", 1, 3 );
  if( op == 1 )
    cout << "La plaga se llevo a " << m.plaga( ) << " individuos." << endl;
  else if( op == 2 )
  {
    m.bendecir( );
    cout << "Una bendicion cae sobre el mundo." << endl;
  }
}

// [NUEVO] Guarda la partida en una de las ranuras
void guardarPartida( const Mundo & m, const string & nombre )
{
  cout << endl << "Ranuras de guardado:" << endl;
  listarRanuras( );
  int s = leerEnteroEnRango( "Ranura (1-5, 0=cancelar): ", 0, MAX_RANURAS );
  if( s == 0 )
    return;
  string otro;
  int f, c;
  if( leerResumen( rutaRanura( s ), otro, f, c ) )
  {
    if( leerEnteroEnRango( "Esa ranura ya tiene una partida. Sobrescribir? (1=si, 0=no): ", 0, 1 ) == 0 )
      return;
  }
  if( m.guardar( rutaRanura( s ), nombre ) )
    cout << "Partida guardada en la ranura " << s << "." << endl;
  else
    cout << "No se pudo guardar la partida." << endl;
}

// [NUEVO] Bucle principal de una partida: muestra el mundo y deja avanzar, intervenir,
//         editar, guardar o salir. Reemplaza al for fijo de turnos de la version anterior.
void simular( Mundo & m, const string & nombre )
{
  bool verTablero = true;            // Despues de una animacion el ultimo cuadro ya esta en pantalla
  while( true )
  {
    if( verTablero )
    {
      cout << endl << "=== " << nombre << " ===" << endl;
      m.mostrar( );
      cout << endl;
      m.mostrarEstado( );
    }
    verTablero = true;
    cout << endl;
    cout << "  1. Avanzar 1 turno"       << endl;
    cout << "  2. Avanzar varios turnos" << endl;
    cout << "  3. Evento divino"         << endl;
    cout << "  4. Editar mundo"          << endl;
    cout << "  5. Guardar partida"       << endl;
    cout << "  6. Volver al menu"        << endl;
    int op = leerEnteroEnRango( "  Opcion: ", 1, 6 );
    if( op == 1 )
    {
      string aviso = m.avanzarTurno( );
      if( !aviso.empty( ) )
        cout << aviso;
    }
    else if( op == 2 )
    {
      int n = leerEnteroEnRango( "Cuantos turnos? (1-100): ", 1, 100 );
      cout << "  Velocidad: 1 = lenta   2 = normal   3 = rapida" << endl;
      int v = leerEnteroEnRango( "  Velocidad (1-3): ", 1, 3 );
      int ms = ( v == 1 ) ? 400 : ( v == 2 ) ? 150 : 50;
      animarTurnos( m, n, ms, nombre );
      verTablero = false;
    }
    else if( op == 3 )
      eventoDivino( m );
    else if( op == 4 )
      colocarEspecies( m );
    else if( op == 5 )
      guardarPartida( m, nombre );
    else
      break;                                      // Volver al menu principal
  }
}

// Main function
int main( )
{
  srand( (unsigned) time( 0 ) );     // Semilla: hace que el azar cambie en cada ejecucion
  activarAnsi( );                    // Colores en la consola (si la consola los soporta)

  while( true )                      // Vuelve al menu al terminar cada simulacion
  {
    int op = pantallaInicio( );
    if( op == 3 )                    // Salir
    {
      cout << endl << "Hasta luego!" << endl;
      break;
    }

    if( op == 1 )                    // Nueva simulacion
    {
      int filas    = leerEnteroEnRango( "\nFilas del tablero (3-20): ",    MIN_TAM, MAX_TAM );
      int columnas = leerEnteroEnRango( "Columnas del tablero (3-20): ",   MIN_TAM, MAX_TAM );
      Mundo m( filas, columnas );
      string nombre = leerNombre( );
      colocarEspecies( m );          // El jugador arma el mundo inicial
      simular( m, nombre );
    }
    else                             // Cargar partida
    {
      cout << endl << "Partidas guardadas:" << endl;
      listarRanuras( );
      int s = leerEnteroEnRango( "Ranura a cargar (1-5, 0=volver): ", 0, MAX_RANURAS );
      if( s == 0 )
        continue;
      string nombre;
      Mundo * m = Mundo::cargar( rutaRanura( s ), nombre );
      if( m == NULL )
      {
        cout << "No se pudo cargar esa ranura (esta vacia o danada)." << endl;
        continue;
      }
      simular( *m, nombre );
      delete m;
    }
  }

  return 0;
}
