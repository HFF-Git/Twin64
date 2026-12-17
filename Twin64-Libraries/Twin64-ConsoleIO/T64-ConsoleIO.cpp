//----------------------------------------------------------------------------------------
//
// Twin64 - A 64-bit CPU Monitor - Console IO
//
//----------------------------------------------------------------------------------------
// Console IO is the piece of code that provides a single character interface 
// for the terminal screen. For the simulator, it is just plain character IO to
// the terminal screen.For the simulator running in CPU mode, the characters are
// taken from and place into the virtual console declared on the IO space.
//
// Unfortunately, PCs and Macs differ. The standard system calls typically buffer
// the input up to the carriage return. To avoid this, the terminal needs to be
// place in "raw" mode. And this is different for the two platforms.
//
//----------------------------------------------------------------------------------------
//
// // Twin64 - A 64-bit CPU Monitor - Console IO
// Copyright (C) 2020 - 2027 Helmut Fieres
//
// This program is free software: you can redistribute it and/or modify it under
// the terms of the GNU General Public License as published by the Free Software 
// Foundation, either version 3 of the License, or any later version.
//
// This program is distributed in the hope that it will be useful, but WITHOUT 
// ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
// FOR A PARTICULAR PURPOSE.  See the GNU General Public License for more details.
// You should have received a copy of the GNU General Public License along with
// this program. If not, see <http://www.gnu.org/licenses/>.
//
//----------------------------------------------------------------------------------------
#include "T64-Common.h"
#include "T64-Util.h"
#include "T64-ConsoleIO.h"

//----------------------------------------------------------------------------------------
// Local name space.
//
//----------------------------------------------------------------------------------------
namespace {

//----------------------------------------------------------------------------------------
// The previous terminal attribute settings. We restore them when the console IO
// object is deleted. There is a handler procedure which we will register at 
// console IO creation.
//
//----------------------------------------------------------------------------------------
#if __APPLE__
struct termios saveTermSetting;

void restoreTerminal( ) {

    tcsetattr(fileno(stdin), TCSANOW, &saveTermSetting);
}
#endif

//----------------------------------------------------------------------------------------
// The output buffer. We actually have two buffers. The first is the standard
// output buffer used with MAC and Linux, the second is the wide character 
// buffer for windows.
//
//----------------------------------------------------------------------------------------
char        outputBuffer[ 1024 ];

#ifdef _WIN32
wchar_t     wideBuf[ 1024 ];
#endif

//----------------------------------------------------------------------------------------
// Sometimes we need to delay a little, and sure enough WIN and Mac have different 
// routines to do so.
//
//----------------------------------------------------------------------------------------
#ifdef _WIN32
#include <windows.h>
#define sleepMilliSeconds (ms ) Sleep( ms )
#else
#include <unistd.h>
#define sleepMilliSeconds( ms ) usleep(( ms ) * 1000 )
#endif

}; // namespace

//----------------------------------------------------------------------------------------
// Object constructor. We will save the current terminal settings and also
// register a handler if the program is terminated via an exit call.
//
//----------------------------------------------------------------------------------------
SimConsoleIO::SimConsoleIO( ) {
  
    #if __APPLE__

    tcgetattr( fileno( stdin ), &saveTermSetting );
    atexit( restoreTerminal );

    #endif  
}

SimConsoleIO::~SimConsoleIO( ) {
    
    #if __APPLE__

    tcsetattr( fileno( stdin ), TCSANOW, &saveTermSetting );
    
    #endif
}

//----------------------------------------------------------------------------------------
// The Simulator works in raw character mode. This is to support basic editing 
// features and IO to the simulator console window when the simulation is active. 
// There is a price to pay in that there is no nice buffering of input and basic 
// line editing capabilities. On Mac/Linux the terminal needs to be set into raw
// character mode. On windows, this seems to work without special setups. Hmm, 
// anyway. This routine will set the raw mode attributes. For a windows system, 
// these methods are a no operation.
//
// There is also a non-blocking IO mode. When the simulator hands over control 
// to the CPU, the console IO is mapped to the PDC console driver and output is 
// directed to the console window. The console IO becomes part of the periodic 
// processing and a key pressed will set the flags in the PDC console driver data.
// We act as"true" hardware. Non-blocking mode is enabled on entry to single step
// and run command and disabled when we are back to the monitor.
//
//----------------------------------------------------------------------------------------
void SimConsoleIO::initConsoleIO( ) {

    #if __APPLE__

    struct termios term;
    tcgetattr( fileno( stdin ), &term );
    term.c_lflag &= ~(static_cast<tcflag_t>( ICANON ) |
                      static_cast<tcflag_t>( ECHO ));
    term.c_cc[VMIN] = 1;
    term.c_cc[VTIME] = 0;
    tcsetattr( STDIN_FILENO, TCSANOW, &term );
    tcflush( fileno( stdin ), TCIFLUSH );
    
    #endif

    #ifdef _WIN32
    
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    #endif
    
    blockingMode  = true;
}

//----------------------------------------------------------------------------------------
// "isConsole" is used by the command interpreter to figure whether we have a 
// true terminal or just read from a file.
//
//----------------------------------------------------------------------------------------
bool  SimConsoleIO::isConsole( ) {
    
    #if __APPLE__

    return( isatty( fileno( stdin )));
    
    #else
    
    return( _isatty( _fileno( stdin )));
    
    #endif
}

//----------------------------------------------------------------------------------------
// "getConsoleSize" will return the current size of the terminal screen in rows
// and columns. Of course there are platform differences.
//
//----------------------------------------------------------------------------------------
void SimConsoleIO::getConsoleSize( size_t *rows, size_t *cols ) {
    
    #if __APPLE__

    struct winsize w;
    if ( ioctl( STDOUT_FILENO, TIOCGWINSZ, &w ) == -1 ) {

        *rows = 24;
        *cols = 80;
    }
    else {

        *rows = w.ws_row;
        *cols = w.ws_col;
    }
    
    #else

    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if ( GetConsoleScreenBufferInfo( GetStdHandle( STD_OUTPUT_HANDLE ), &csbi ) ) {

        *cols = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        *rows = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
    }
    else {

        *rows = 24;
        *cols = 80;
    }

    #endif
}

//----------------------------------------------------------------------------------------
// "setNonBlockingMode" will put the terminal into blocking or non-blocking mode.
// For the command interpreter we will use the blocking mode, i.e. we wait for
// character input. When the CPU runs, the console IO must be in non-blocking, 
// and we check for input on each CPU "tick".
//
//----------------------------------------------------------------------------------------
void SimConsoleIO::setNonBlockingMode( bool enabled ) {
    
    #if __APPLE__
    
    int flags = fcntl( STDIN_FILENO, F_GETFL, 0 );
    if ( flags == -1 ) {
        
        // ??? error ....
    }
    else {
        
        if ( enabled ) flags |= O_NONBLOCK;
        else           flags &= ~O_NONBLOCK;
        
        if ( fcntl( STDIN_FILENO, F_SETFL, flags ) == -1 ) {
               
            // ??? error ....
        }
    }

    #endif
    
    blockingMode = enabled;
}

bool SimConsoleIO::isBlockingMode( ) {

    return( ! blockingMode );
}

//----------------------------------------------------------------------------------------
// "readConsoleChar" is the single entry point to get a character from keyboard
// input. On Mac/Linux, this is the "read" system call. If there is no character 
// available, a zero is returned, otherwise the character.
//
// On Windows there is a similar call, which does just return one character at 
// a time. However, there seems to be no real waiting function. Instead, the 
// "_kbhit" tests for a keyboard input. In blocking mode, we will loop for a 
// keyboard input and then get the character. We also delay a little to avoid a
// busy loop.In non-blocking mode, we test the keyboard and return either the 
// character typed or a zero.
//
//----------------------------------------------------------------------------------------
int SimConsoleIO::readChar( ) {
    
    #if __APPLE__

    char ch;
    if ( read( STDIN_FILENO, &ch, 1 ) == 1 ) return( ch );
    else return ( 0 );

    #else
    
     if ( blockingMode ) {
        
        while ( ! _kbhit( )) Sleep( 50 );
        return( _getch( ));
    }
    else {
        
        if ( _kbhit( )) {
        
            int ch = _getch();
            return ( ch );
        }
        else return( 0 );
    }

    #endif
}

//----------------------------------------------------------------------------------------
// "writeChars" is the single entry point to write to the terminal. On Mac or 
// Linux, we still try to send out the data in batches to the terminal emulator 
// for better stability. In Windows we additionally face the issue handling
// wide characters. The code below uses UTF16 characters when printing.
//
//----------------------------------------------------------------------------------------
size_t SimConsoleIO::writeChars( const char *format, ... ) {

    va_list args;
    va_start( args, format );
    int len = vsnprintf( outputBuffer, sizeof( outputBuffer ), format, args );
    va_end( args );

    if ( len <= 0 ) return ( 0 );

    #if __APPLE__ || __linux__

    const char  *p          = outputBuffer;
    ssize_t      remaining  = len;

    while ( remaining > 0   ) {

        ssize_t n = write( STDOUT_FILENO, p, static_cast<size_t>( remaining ));

        if (( n < 0 ) && ( errno == EINTR )) continue;
        if ( n <= 0 ) break;
        
        p         += n;
        remaining -= n;
    }

    tcdrain( STDOUT_FILENO );
   
    #else

    int wlen = MultiByteToWideChar( CP_UTF8,
                                    0,
                                    outputBuffer,
                                    len,
                                    wideBuf,
                                    sizeof(wideBuf) / sizeof( wideBuf[0] )
    );

    DWORD written;

    WriteConsoleW( GetStdHandle(STD_OUTPUT_HANDLE),
                   wideBuf,
                   wlen,
                   &written,
                   NULL
                 );

    #endif

    return ( static_cast<size_t>( len ));
}

//****************************************************************************************
//****************************************************************************************
//
// Console IO Formatter routines.
//
//----------------------------------------------------------------------------------------
// The Simulator output mode is a buffered I/O where all characters are placed in
// an output buffer consisting of lines of text. When the command window is drawn,
// the text is taken form the this output buffer. The formatter class contains 
// the escape routines to manage the display printing.
//
//----------------------------------------------------------------------------------------

//----------------------------------------------------------------------------------------
// Escape code functions.
//
//----------------------------------------------------------------------------------------
void SimFormatter::eraseChar( ) {
    
    writeChars( "\033[D \033[P" );
}

void SimFormatter::writeCursorLeft( ) {
    
    writeChars( "\033[D" );
}

void SimFormatter::writeCursorRight( ) {
    
    writeChars( "\033[C" );
}

void SimFormatter::writeScrollUp( unsigned n ) {
    
    writeChars( "\033[%dS", n );
}

void SimFormatter::writeScrollDown( unsigned n ) {
    
    writeChars( "\033[%dT", n );
}

void SimFormatter::writeCarriageReturn( ) {

    #if __APPLE__
        writeChars( "\n" );
    #else 
        writeChars( "\r\n" );
    #endif
}

void SimFormatter::writeCharAtLinePos( int ch, unsigned pos ) {
    
    writeChars( "\033[%dG\033[1@%c", pos, ch );
}

void SimFormatter::clearScreen( ) {
    
    writeChars( "\x1b[2J" );
    writeChars( "\x1b[3J" );
}

void SimFormatter::clearLine( ) {
    
    writeChars( "\x1b[2K" );
}

void SimFormatter::clearToEndOfLine( ) {
    
    writeChars( "\x1b[K" );
}

void SimFormatter::setAbsCursor( unsigned row, unsigned col ) {
    
    writeChars( "\x1b[%d;%dH", row, col );
}

void SimFormatter::setCursorInLine( unsigned col ) {
    
    writeChars( "\x1b[%dG", col );
}

void SimFormatter::setWindowSize( unsigned row, unsigned col ) {
    
    writeChars( "\x1b[8;%d;%dt", row, col );
}

void SimFormatter::setScrollArea( unsigned start, unsigned end ) {
    
    writeChars( "\x1b[%d;%dr", start, end );
}

void SimFormatter::clearScrollArea( ) {
    
    writeChars( "\x1b[r" );
}

//----------------------------------------------------------------------------------------
// Console output is also used to print out window forms. A window will consist
// of lines with lines having fields on them. A field has a set of attributes 
// such as foreground and background colors, bold characters and so on. This 
// routine sets the attributes based on the format descriptor. If the descriptor
// is zero, we will just stay where we are with the attribute setting.
//
//----------------------------------------------------------------------------------------
void SimFormatter::setFmtAttributes( uint32_t fmtDesc ) {
    
    if ( fmtDesc != 0 ) {
        
        writeChars( "\x1b[0m" );
        if ( fmtDesc & FMT_BOLD )           writeChars( "\x1b[1m" );
        if ( fmtDesc & FMT_HALF_BRIGHT )    writeChars( "\x1b[2m" );
        if ( fmtDesc & FMT_UNDER_LINE )     writeChars( "\x1b[4m" );
        if ( fmtDesc & FMT_BLINK )          writeChars( "\x1b[5m" );
        if ( fmtDesc & FMT_INVERSE )        writeChars( "\x1b[7m" );
        
        switch ( fmtDesc & 0xF ) { // BG Color
                    
            case 1:     writeChars( "\x1b[49m"); break;
            case 2:     writeChars( "\x1b[41m"); break;
            case 3:     writeChars( "\x1b[42m"); break;
            case 4:     writeChars( "\x1b[43m"); break;
            case 5:     writeChars( "\x1b[44m"); break;
            case 6:     writeChars( "\x1b[45m"); break;
            case 7:     writeChars( "\x1b[46m"); break;
            case 8:     writeChars( "\x1b[47m"); break;
            default:    writeChars( "\x1b[49m");
        }
        
        switch (( fmtDesc >> 4 ) & 0xF ) { // FG Color
                
            case 1:   writeChars( "\x1b[39m");              break;
            case 2:   writeChars( "\x1b[30m");              break;
            case 3:   writeChars( "\x1b[31m");              break;
            case 4:   writeChars( "\x1b[32m");              break;
            case 5:   writeChars( "\x1b[33m");              break;
            case 6:   writeChars( "\x1b[34m");              break;
            case 7:   writeChars( "\x1b[35m");              break;
            case 8:   writeChars( "\x1b[36m");              break;
            case 9:   writeChars( "\x1b[37m");              break;
            case 10:  writeChars( "\x1b[38;2;192;96;0m");   break; 
            case 11:  writeChars( "\x1b[38;2;255;191;0m");  break; 
            case 12:  writeChars( "\x1b[38;2;0;160;160m");  break;
            case 13:  writeChars( "\x1b[38;2;160;64;255m"); break; 
            default:  writeChars( "\x1b[39m");
        }
    }
}

//----------------------------------------------------------------------------------------
// Just emit blanks.
//
//----------------------------------------------------------------------------------------
size_t SimFormatter::printBlanks( unsigned len ) {

    for ( unsigned i = 0; i < len; i++ ) writeChars( " " );
    return( len );
}

//----------------------------------------------------------------------------------------
// Emit a separator line. It will draw a solid line for N columns. The separator
// is typically used to logically separate sub-windows.
//
//----------------------------------------------------------------------------------------
size_t SimFormatter::printSeparator( size_t len, bool light ) {

    writeChars( "\033[90m") ;
    
    for ( size_t i = 0; i < len - 1; i++ ) {

        if ( light ) writeChars("\xE2\x94\x80");
        else         writeChars("\xE2\x94\x81");
    }

    writeChars( "\033[0m");
    return( len );
}

//----------------------------------------------------------------------------------------
// Routine for putting out simple text. We make sure that the string length is 
// in the range of what the text size could be.
//
//----------------------------------------------------------------------------------------
size_t SimFormatter::printText( const char *text, size_t maxLen ) {
    
    if ( strlen( text ) <= maxLen ) {
        
        return( writeChars( "%s", text ));
    }
    else {
     
        if ( maxLen > 4 ) {

            for ( size_t i = 0; i < maxLen - 3; i++  ) writeChars( "%c", text[ i ] );
            writeChars( "..." );

            return( maxLen );
        }
        else {

            for ( size_t i = 0; i < maxLen; i++  ) writeChars( "." );
            return( maxLen );
        }
    }
}

//----------------------------------------------------------------------------------------
// We often need to print a bit of a machine word. If set in upper case, if 
// cleared in lower case.
// 
//----------------------------------------------------------------------------------------
char SimFormatter::printBit( T64Word val, unsigned pos, char printChar ) {

    if ( pos <= 63 ) {

        if (( val >> pos ) & 0x1 )  
            return ( static_cast<char>( toupper( printChar )));
        else                        
            return ( static_cast<char>( tolower( printChar )));
    }
    else return ( '*' );
}

//----------------------------------------------------------------------------------------
// "printNumber" will print the number in the selected format. There quite a few
// formats to ease the printing of large numbers as we have in 64-bit system.
// If the "invalid number" option is set in addition to the number format, the 
// format is filled with asterisks instead of numbers.
//
//----------------------------------------------------------------------------------------
size_t SimFormatter::printNumber( T64Word val, uint32_t fmtDesc ) {

    if ((( fmtDesc >> 8 ) & 0xF ) > 0 ) {

        switch (( fmtDesc >> 8 ) & 0xF ) {

            case 1: { // HEX as is

            size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X ) 
                        len += writeChars( "0x" ); 

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "**" );          
                else                             
                    len += writeChars( "%" PRIx64 "\n", val );
                    
                return ( len );

            } break;

            case 2: { // HEX_2

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                        len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM )
                    len += writeChars( "**" );          
                else 
                    len += writeChars( "%02x", val & 0xFF );
                
                return( len );

            } break;

            case 3: { // HEX_4

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM )
                    len += writeChars( "****" );          
                else 
                    len += writeChars( "%04x", val & 0xFFFF );

                return( len );

            } break;

            case 4: { // HEX_8

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM )
                    len += writeChars( "****" "****" );         
                else 
                    len += writeChars( "%08x", val & 0xFFFFFFFF );
                
                return( len );

            } break;

            case 5: { // HEX_16

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "****" "****" "****" "****" );
                else 
                    len += writeChars( "%016x", val );
                
                return( len );

            } break;

            case 6: { // FMT_HEX_2_4

                size_t len = 0;
                
                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "**_****" );
                else
                    len += writeChars( "%02x_%04x", 
                                      (( val >> 16 ) & 0xFF   ),
                                      (( val       ) & 0xFFFF ));
                
                return( len );

            } break;

            case 7: { // FMT_HEX_4_4

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "****_****" );
                else
                    len += writeChars( "%04x_%04x", 
                                      (( val >> 16 ) & 0xFFFF ),
                                      (( val       ) & 0xFFFF ));
                return( len );

            } break;

            case 8: { // FMT_HEX_2_4_4

                size_t len = 0;
                
                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "**_****_****" );
                else 
                    len += writeChars( "%02x_%04x_%04x", 
                                      (( val >> 32 ) & 0xFF   ),
                                      (( val >> 16 ) & 0xFFFF ),
                                      (( val       ) & 0xFFFF ));

                return( len );

            } break;

            case 9: { // FMT_HEX_4_4_4

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "****_****_****" );
                else 
                    len += writeChars( "%04x_%04x_%04x", 
                                      (( val >> 32 ) & 0xFFFF ),
                                      (( val >> 16 ) & 0xFFFF ),
                                      (( val       ) & 0xFFFF ));

                return( len );

            } break;

            case 10: { // FMT_HEX_2_4_4_4

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "**_****_****_****" );
                else
                    len += writeChars( "%02x_%04x_%04x_%04x", 
                                      (( val >> 48 ) & 0xFF   ),
                                      (( val >> 32 ) & 0xFFFF ),
                                      (( val >> 16 ) & 0xFFFF ),
                                      (( val       ) & 0xFFFF ));

                return( len );

            } break;

            case 11: { // FMT_HEX_4_4_4_4

                size_t len = 0;

                if ( fmtDesc & FMT_PREFIX_0X )   
                    len += writeChars( "0x" );

                if ( fmtDesc & FMT_INVALID_NUM ) 
                    len += writeChars( "****_****_****_****" );
                else
                    len += writeChars( "%04x_%04x_%04x_%04x", 
                                      (( val >> 48 ) & 0xFFFF ),
                                      (( val >> 32 ) & 0xFFFF ),
                                      (( val >> 16 ) & 0xFFFF ),
                                      (( val       ) & 0xFFFF ));
                return( len );

            } break;

            default: return ( writeChars ( "*num*" ));
        }
    }
    else  if ((( fmtDesc >> 12 ) & 0xF ) > 0 ) {

        switch (( fmtDesc >> 12 ) & 0xF ) {

            case 1: { // DEC as is

                return ( writeChars( "%d", val));

            } break;

            case 2: { // DEC_32

                return ( writeChars( "%10" PRId32, val ));

            } break;


            case 3: { // DEC_64

                return ( writeChars( "%20" PRId64, val ));

            } break;

            case 8: { // ASCII_4

                size_t        len = 0;
                unsigned char bytes[ 4 ];

                for ( int i = 0; i < 4; i++ )
                    bytes[ i ] = ( val >> ( 8 * ( 3 - i ))) & 0xFF;

                len += writeChars( "\"");
                for ( int i = 0; i < 4; i++ ) {
                    
                    unsigned char c = bytes[i];
                    
                    if ( isprint(c)) len += writeChars( "%c", c );
                    else             len += writeChars( "." );
                }
                
                len += writeChars( "\"" );

                return( len );

            } break; 

            case 9: { // ASCII_8

                size_t        len = 0;
                unsigned char bytes[ 8 ];

                for ( int i = 0; i < 8; i++ )
                    bytes[ i ] = ( val >> (8 * ( 7 - i ))) & 0xFF;

                len += writeChars( "\"" );
                for ( int i = 0; i < 8; i++ ) {
                    
                    unsigned char c = bytes[ i ];
                    
                    if (isprint(c)) len += writeChars( "%c", c );
                    else            len += writeChars( "." );
                }
                len += writeChars( "\"" );

                return( len );

            } break;

            default: return ( writeChars ( "*num*" ));
        }
    }
    else return( writeChars( "*num*" ));
}

//----------------------------------------------------------------------------------------
// This routine returns the number of character needed for a numeric value 
// based on the format descriptor. The optional value parameter is only used
// for decimal numbers with a FNT_DEC formatter option, where the actual value 
// determines the number of character required.
//
//----------------------------------------------------------------------------------------
size_t SimFormatter::numberFmtLen( uint32_t fmtDesc, T64Word val ) {
    
    if ((( fmtDesc >> 8 ) & 0xF ) > 0 ) {

        size_t prefixLen = (( fmtDesc & FMT_PREFIX_0X ) ? 2 : 0 );

        switch (( fmtDesc >> 8 ) & 0xF ) {

            case 1: { // HEX

                size_t len = prefixLen + 1;

                val = abs( val );
                
                while ( val & 0xF ) {

                    val >>= 4;
                    len ++;
                }
                
                return( len );

            } break;

            case 2:     return (  2 + prefixLen );   // HEX_2
            case 3:     return (  4 + prefixLen );   // HEX_4
            case 4:     return (  8 + prefixLen );   // HEX_8
            case 5:     return ( 16 + prefixLen );   // HEX_16
            case 6:     return (  7 + prefixLen );   // FMT_HEX_2_4
            case 7:     return (  9 + prefixLen );   // FMT_HEX_4_4
            case 8:     return ( 12 + prefixLen );   // FMT_HEX_2_4_4
            case 9:     return ( 14 + prefixLen );   // FMT_HEX_4_4_4
            case 10:    return ( 17 + prefixLen );   // FMT_HEX_2_4_4_4
            case 11:    return ( 19 + prefixLen );   // FMT_HEX_4_4_4_4
            default:    return( 0 );
        }
    }
    else if ((( fmtDesc >> 12 ) & 0xF ) > 0 ) { 

        switch (( fmtDesc >> 12 ) & 0xF ) {

            case 1: { // DEC

                size_t len = (( val < 0 ) ? 2 : 1 );

                val = abs( val );
                
                while ( val >= 10 ) {

                    val /= 10;
                    len ++;
                }
                
                return( len );

            } break;

            case 2:  return( 10 ); // FMT_DEC_32

            case 3:  return( 20 ); // FMT_DEC_64; 

            case 8:  return( 6 );  // ASCII_4

            case 9:  return( 10 ); // ASCII_8

            default: return( 0 );
        }
    }
    else return ( 0 );
}
