/* PowerPoint delay-loads this optional Media Foundation entry point when
 * starting Presenter View. Wine has no sensor activity monitor. */
#include <windows.h>

typedef struct IMFSensorActivitiesReportCallback IMFSensorActivitiesReportCallback;
typedef struct IMFSensorActivityMonitor IMFSensorActivityMonitor;

__declspec(dllexport) HRESULT WINAPI MFCreateSensorActivityMonitor(
    IMFSensorActivitiesReportCallback *callback, IMFSensorActivityMonitor **monitor)
{
    (void)callback;
    if (!monitor) return E_POINTER;
    *monitor = NULL;
    return E_NOTIMPL;
}
