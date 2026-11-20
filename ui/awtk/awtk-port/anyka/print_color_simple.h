#define COLOR_BEGIN              "\033[%d;%d;%dm"
#define COLOR_END                "\033[0m"

#define COLOR_MODE_NORMAL        0                                              //ȱʡģʽ
#define COLOR_MODE_BOLD          1                                              //����
#define COLOR_MODE_UNDERLINED    4                                              //�»���
#define COLOR_MODE_BLINK         5                                              //��˸
#define COLOR_MODE_NEGATIVE      7                                              //��ɫ

#define COLOR_BACK_BLACK         40
#define COLOR_BACK_RED           41
#define COLOR_BACK_GREEN         42
#define COLOR_BACK_YELLOW        43
#define COLOR_BACK_BLUE          44
#define COLOR_BACK_PURPLE        45
#define COLOR_BACK_CYAN          46
#define COLOR_BACK_WHITE         47

#define COLOR_FRONT_BLACK        30
#define COLOR_FRONT_RED          31
#define COLOR_FRONT_GREEN        32
#define COLOR_FRONT_YELLOW       33
#define COLOR_FRONT_BLUE         34
#define COLOR_FRONT_PURPLE       35
#define COLOR_FRONT_CYAN         36
#define COLOR_FRONT_WHITE        37

#if OS_NAME_LINUX
#define DEBUG_PRINT( COLOR_MODE , COLOR_BACK , COLOR_FRONT , ... )  \
if( 1 ) { \
    printf( "\033[%d;%d;%dm[%d:%ld]%s:%d:%s( ) " , \
            COLOR_MODE , COLOR_BACK , COLOR_FRONT , \
            getpid(), ( long int )syscall( 224 ), __FILE__ , __LINE__ , __func__ ); \
    printf( __VA_ARGS__ ); \
    printf( "%s" , COLOR_END ) ; \
    fflush( stdout ); \
}
#else
#define DEBUG_PRINT( COLOR_MODE , COLOR_BACK , COLOR_FRONT , ... )  \
if( 1 ) { \
    printf( "\033[%d;%d;%dm %s:%d:%s( ) " , \
            COLOR_MODE , COLOR_BACK , COLOR_FRONT , \
            __FILE__ , __LINE__ , __func__ ); \
    printf( __VA_ARGS__ ); \
    printf( "%s" , COLOR_END ) ; \
    fflush( stdout ); \
}
#endif

#define DEBUG_VAL( COLOR_MODE , COLOR_BACK , COLOR_FRONT , ... )  \
if( 1 ) { \
    printf( "\033[%d;%d;%dm" , \
            COLOR_MODE , COLOR_BACK , COLOR_FRONT ); \
    printf( __VA_ARGS__ ); \
    printf( "%s" , COLOR_END ) ; \
    fflush( stdout ); \
}
