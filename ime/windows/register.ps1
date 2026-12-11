$code = @'
using System.Runtime.InteropServices;
public class TrRegMode {
  [DllImport(@"D:\TR\ime\windows\build\TRIME_mode.dll", CallingConvention=CallingConvention.StdCall)]
  public static extern int DllRegisterServer();
}
'@
Add-Type -TypeDefinition $code
$hr = [TrRegMode]::DllRegisterServer()
Write-Host ('hr=0x{0:X8}' -f $hr)
