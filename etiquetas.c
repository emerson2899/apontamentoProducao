// etiqueta_epl.c
// Compile:
// Visual Studio: cl /EHsc etiqueta_epl.c /link winspool.lib
// MinGW: gcc -o etiqueta_epl.exe etiqueta_epl.c -lwinspool

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <windows.h>
#include <winspool.h>

#pragma comment(lib, "winspool.lib")

#define PRINTER_NAME "ELGIN L42PRO FULL"  // ajuste se necessário
#define USUARIOS_CSV "usuarios.csv"
#define PRODUCOES_CSV "producoes.csv"
#define LOG_FILE "log.txt"

// Estrutura usuário
typedef struct {
    int id;
    char nome[128];
    int start_min; // minutos desde meia-noite
    int end_min;
} Usuario;

Usuario *usuarios = NULL;
int usuarios_count = 0;

// utilitários de tempo
static int hhmm_to_minutes(const char *hhmm) {
    int h=0,m=0;
    if (!hhmm || sscanf(hhmm, "%d:%d", &h, &m) < 1) return -1;
    return h*60 + m;
}

static void now_datetime(char *date_buf, size_t dbsz, char *time_buf, size_t tbsz) {
    time_t t = time(NULL);
    struct tm local;
    localtime_s(&local, &t);
    snprintf(date_buf, dbsz, "%02d/%02d/%04d", local.tm_mday, local.tm_mon+1, local.tm_year+1900);
    snprintf(time_buf, tbsz, "%02d:%02d:%02d", local.tm_hour, local.tm_min, local.tm_sec);
}

static int is_within_shift(int now_min, int start_min, int end_min) {
    if (start_min <= end_min) {
        return now_min >= start_min && now_min <= end_min;
    } else {
        // cruza meia-noite
        return now_min >= start_min || now_min <= end_min;
    }
}

// carrega usuarios.csv
int load_users_from_csv(const char *path) {
    FILE *f = fopen(path, "r");
    if (!f) {
        printf("Nao encontrou %s. Crie o arquivo com o formato: ID;Nome;Inicio;Fim\n", path);
        return 0;
    }
    char line[512];
    int capacity = 8;
    usuarios = (Usuario*)malloc(sizeof(Usuario)*capacity);
    usuarios_count = 0;
    while (fgets(line, sizeof(line), f)) {
        // ignorar linhas vazias ou cabeçalho
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0' || *p == '\n' || *p == '\r') continue;
        if (strchr(line, ';') == NULL) continue;

        // parse
        char *token;
        char *saveptr = NULL;
        token = strtok_s(line, ";\n\r", &saveptr);
        if (!token) continue;
        int id = atoi(token);

        token = strtok_s(NULL, ";\n\r", &saveptr);
        if (!token) continue;
        char nome[128]; strncpy(nome, token, sizeof(nome)); nome[sizeof(nome)-1]=0;

        token = strtok_s(NULL, ";\n\r", &saveptr);
        if (!token) continue;
        char inicio[16]; strncpy(inicio, token, sizeof(inicio)); inicio[sizeof(inicio)-1]=0;

        token = strtok_s(NULL, ";\n\r", &saveptr);
        if (!token) continue;
        char fim[16]; strncpy(fim, token, sizeof(fim)); fim[sizeof(fim)-1]=0;

        if (usuarios_count >= capacity) {
            capacity *= 2;
            usuarios = (Usuario*)realloc(usuarios, sizeof(Usuario)*capacity);
        }
        usuarios[usuarios_count].id = id;
        strncpy(usuarios[usuarios_count].nome, nome, sizeof(usuarios[usuarios_count].nome));
        usuarios[usuarios_count].start_min = hhmm_to_minutes(inicio);
        usuarios[usuarios_count].end_min = hhmm_to_minutes(fim);
        usuarios_count++;
    }
    fclose(f);
    return usuarios_count;
}

Usuario* find_user_by_id(int id) {
    for (int i = 0; i < usuarios_count; ++i) {
        if (usuarios[i].id == id) return &usuarios[i];
    }
    return NULL;
}

// grava producoes.csv (append) com cabeçalho se necessario
void append_producao_csv(int userid, const char *nome, const char *data, const char *hora,
                         const char *tipoRoda, const char *modelo, const char *maquina,
                         const char *gm, const char *peso) {
    FILE *f = fopen(PRODUCOES_CSV, "a");
    if (!f) {
        printf("Erro ao abrir %s para escrita.\n", PRODUCOES_CSV);
        return;
    }
    // escrever cabeçalho se arquivo vazio
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    if (sz == 0) {
        fprintf(f, "Usuario;Nome;Data;Hora;TipoRoda;Modelo;Maquina;GM;Peso\n");
    }
    fprintf(f, "%d;%s;%s;%s;%s;%s;%s;%s;%s\n",
            userid, nome, data, hora, tipoRoda, modelo, maquina, gm, peso);
    fclose(f);
}

void append_log(const char *msg) {
    FILE *f = fopen(LOG_FILE, "a");
    if (!f) return;
    time_t t = time(NULL);
    struct tm local;
    localtime_s(&local, &t);
    char buf[64];
    snprintf(buf, sizeof(buf), "%02d/%02d/%04d %02d:%02d:%02d",
             local.tm_mday, local.tm_mon+1, local.tm_year+1900,
             local.tm_hour, local.tm_min, local.tm_sec);
    fprintf(f, "[%s] %s\n", buf, msg);
    fclose(f);
}

// envia buffer RAW para impressora via WinSpool WritePrinter
int send_to_printer(const char *printer_name, const unsigned char *data, DWORD len) {
    HANDLE hPrinter = NULL;
    DOC_INFO_1A docInfo;
    DWORD written = 0;
    BOOL ok;

    if (!OpenPrinterA((LPSTR)printer_name, &hPrinter, NULL)) {
        printf("Erro: nao foi possivel abrir a impressora '%s'.\n", printer_name);
        return 0;
    }

    docInfo.pDocName = "EtiquetaEPL";
    docInfo.pOutputFile = NULL;
    docInfo.pDatatype = "RAW";

    if (!StartDocPrinterA(hPrinter, 1, (LPBYTE)&docInfo)) {
        printf("StartDocPrinter falhou.\n");
        ClosePrinter(hPrinter);
        return 0;
    }
    if (!StartPagePrinter(hPrinter)) {
        printf("StartPagePrinter falhou.\n");
        EndDocPrinter(hPrinter);
        ClosePrinter(hPrinter);
        return 0;
    }

    ok = WritePrinter(hPrinter, (LPVOID)data, len, &written);

    EndPagePrinter(hPrinter);
    EndDocPrinter(hPrinter);
    ClosePrinter(hPrinter);

    if (!ok || written != len) {
        printf("WritePrinter erro. Bytes escritos: %lu (esperado %lu)\n", (unsigned long)written, (unsigned long)len);
        return 0;
    }
    return 1;
}

// monta etiqueta EPL2 (aproximação baseada na foto)
// ajuste posições/tamanhos conforme necessário
void montar_etiqueta_epl(char *out_buf, size_t buf_sz,
                         const char *tipoRoda, const char *modelo,
                         const char *maquina, const char *operador,
                         const char *hora, const char *data,
                         const char *gm, const char *peso) {
    // Exemplos de comandos EPL:
    // N = new label
    // q = largura da etiqueta (dots)
    // A x,y,font,rotation,x_mul,y_mul,reverse,"text"
    // P1 = print 1 copy
    // Observe: unidades e fontes podem variar conforme a impressora; ajuste se necessário.
    char tmp[4096];
    size_t pos = 0;

    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "N\n"              // nova etiqueta
        "q380\n"           // largura do rolo (ajuste se necessário)
        "Q200,24\n"        // comprimento e gap (ajuste)
    );

    // Top: TipoRoda e Modelo - em uma linha (font 4 = maior)
    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "A30,10,0,4,1,1,N,\"%s    %s\"\n", tipoRoda, modelo);

    // MAQ line (um pouco abaixo)
    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "A30,50,0,3,1,1,N,\"MAQ %s\"\n", maquina);

    // OP
    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "A30,90,0,3,1,1,N,\"OP: %s\"\n", operador);

    // HORA
    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "A30,130,0,3,1,1,N,\"HORA: %s\"\n", hora);

    // DATA
    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "A30,160,0,3,1,1,N,\"DATA: %s\"\n", data);

    // GM
    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "A30,190,0,3,1,1,N,\"GM: %s\"\n", gm);

    // PESO
    pos += snprintf(tmp+pos, sizeof(tmp)-pos,
        "A30,220,0,3,1,1,N,\"PESO: %s\"\n", peso);

    // imprimir 1 copia
    pos += snprintf(tmp+pos, sizeof(tmp)-pos, "P1\n");

    // copiar para out_buf
    strncpy(out_buf, tmp, buf_sz-1);
    out_buf[buf_sz-1] = 0;
}

int main(void) {
    printf("=== Sistema de Etiqueta (EPL) - Windows ===\n");

    // carregar usuarios
    if (!load_users_from_csv(USUARIOS_CSV)) {
        printf("Falha ao carregar usuarios. Certifique-se que %s existe.\n", USUARIOS_CSV);
        return 1;
    }

    int userid;
    printf("Digite o numero do usuario: ");
    if (scanf("%d", &userid) != 1) {
        printf("Entrada invalida.\n");
        return 1;
    }
    getchar(); // limpar newline

    Usuario *u = find_user_by_id(userid);
    if (!u) {
        printf("Usuario nao encontrado.\n");
        return 1;
    }

    // checar horario atual
    time_t t = time(NULL);
    struct tm local;
    localtime_s(&local, &t);
    int now_min = local.tm_hour * 60 + local.tm_min;

    if (!is_within_shift(now_min, u->start_min, u->end_min)) {
        printf("Fora do horario do turno do operador (%s). Acesso negado.\n", u->nome);
        return 1;
    }

    // coletar dados
    char tipoRoda[32], modelo[32], maquina[32], gm[32], peso[32];
    printf("Tipo da roda (ex: 35): ");
    fgets(tipoRoda, sizeof(tipoRoda), stdin); tipoRoda[strcspn(tipoRoda, "\r\n")] = 0;
    printf("Modelo (ex: M40): ");
    fgets(modelo, sizeof(modelo), stdin); modelo[strcspn(modelo, "\r\n")] = 0;
    printf("Maquina (ex: 13): ");
    fgets(maquina, sizeof(maquina), stdin); maquina[strcspn(maquina, "\r\n")] = 0;
    printf("Grama/Metro (GM): ");
    fgets(gm, sizeof(gm), stdin); gm[strcspn(gm, "\r\n")] = 0;
    printf("Peso (kg): ");
    fgets(peso, sizeof(peso), stdin); peso[strcspn(peso, "\r\n")] = 0;

    // data/hora atual
    char datebuf[32], timebuf[32];
    now_datetime(datebuf, sizeof(datebuf), timebuf, sizeof(timebuf));

    // salvar producao
    append_producao_csv(u->id, u->nome, datebuf, timebuf, tipoRoda, modelo, maquina, gm, peso);

    // log
    char lmsg[512];
    snprintf(lmsg, sizeof(lmsg), "Operador %s (ID %d) - Roda %s %s - Maq %s - GM %s - Peso %s - %s %s",
             u->nome, u->id, tipoRoda, modelo, maquina, gm, peso, datebuf, timebuf);
    append_log(lmsg);

    // montar etiqueta EPL
    char etiqueta[4096];
    montar_etiqueta_epl(etiqueta, sizeof(etiqueta), tipoRoda, modelo, maquina, u->nome, timebuf, datebuf, gm, peso);

    // enviar etiqueta para impressora
    printf("Enviando etiqueta para impressora '%s' ...\n", PRINTER_NAME);
    if (send_to_printer(PRINTER_NAME, (unsigned char*)etiqueta, (DWORD)strlen(etiqueta))) {
        printf("Impressao enviada com sucesso.\n");
        append_log("Impressao enviada com sucesso.");
    } else {
        printf("Falha ao enviar impressao. Verifique nome/driver/permissao.\n");
        append_log("Falha ao enviar impressao.");
    }

    // liberar memoria de usuarios
    if (usuarios) free(usuarios);

    return 0;
}
