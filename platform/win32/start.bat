@echo off
rem Convenience shim: launches koreader.cmd from this directory.
"%~dp0koreader.cmd" %*
exit /b %ERRORLEVEL%
