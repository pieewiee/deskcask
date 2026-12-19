/* Only the loopback HTTP server in test_outlook_http.py is contacted. */
#define UNICODE
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) {printf("test: failure at line %d, error %lu\n", __LINE__, GetLastError()); return 1;} } while(0)
int main(int argc, char **argv)
{
    CHECK(argc==2);
    int port=atoi(argv[1]);
    CHECK(port>0 && port<=65535);
    HINTERNET session=WinHttpOpen(L"Office loopback test",WINHTTP_ACCESS_TYPE_NO_PROXY,NULL,NULL,0);
    CHECK(session && WinHttpSetTimeouts(session,2000,2000,2000,2000));
    HINTERNET conn=WinHttpConnect(session,L"127.0.0.1",port,0);
    CHECK(conn);
    HINTERNET req=WinHttpOpenRequest(conn,L"GET",L"/",NULL,NULL,NULL,0);
    CHECK(req);
    for (int i=0;i<24;i++) {
        CHECK(WinHttpSendRequest(req,NULL,0,NULL,0,0,0));
        CHECK(WinHttpReceiveResponse(req,NULL));
        DWORD n=0,status=0,size=sizeof(status);
        CHECK(WinHttpQueryHeaders(req,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&size,NULL));
        CHECK(status==200);
        /* Reuse a handle with an unread response, a partial response and at EOF. */
        if (i%6==0) continue;
        char buf[10]={0};
        CHECK(WinHttpReadData(req,buf,1,&n) && n==1 && buf[0]=='A');
        if (i%6==1) continue;
        DWORD total=n;
        while (n && total<sizeof(buf)) {
            CHECK(WinHttpReadData(req,buf+total,sizeof(buf)-total,&n));
            total+=n;
        }
        CHECK(total==4 && !memcmp(buf,"ABCD",4));
        CHECK(WinHttpReadData(req,buf,1,&n) && !n);
        CHECK(WinHttpQueryDataAvailable(req,&n) && !n);
    }
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(conn);
    WinHttpCloseHandle(session);
    puts("test: 24 loopback responses, request reuse, header length and EOF passed");
    return 0;
}
