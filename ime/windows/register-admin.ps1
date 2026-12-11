$dll = 'D:\TR\ime\windows\build\TRIME_han.dll'
$log = 'D:\TR\ime\windows\build\reg-admin.txt'
$lines = @()
$lines += reg add 'HKLM\Software\Classes\CLSID\{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}\InProcServer32' /ve /d $dll /f
$lines += reg add 'HKCU\Software\Classes\CLSID\{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}\InProcServer32' /ve /d $dll /f
$lines += reg add 'HKLM\Software\Microsoft\CTF\TIP\{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}\LanguageProfile\0x00000804\{C2A91E70-51D4-4B88-A1E3-66F0D4C8A217}' /v Description /t REG_SZ /d TR /f
$lines += reg add 'HKLM\Software\Microsoft\CTF\TIP\{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}\LanguageProfile\0x00000804\{C2A91E70-51D4-4B88-A1E3-66F0D4C8A217}' /v IconFile /t REG_SZ /d $dll /f
$lines += reg add 'HKLM\Software\Microsoft\CTF\TIP\{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}\LanguageProfile\0x00000804\{C2A91E70-51D4-4B88-A1E3-66F0D4C8A217}' /v IconIndex /t REG_DWORD /d 0 /f
$lines += reg delete 'HKLM\Software\Microsoft\CTF\TIP\{8F3A1C2E-6B44-4E1A-9C55-7A2D4E91B6F0}\LanguageProfile\0x00000404' /f
$lines | Set-Content -Encoding utf8 $log

