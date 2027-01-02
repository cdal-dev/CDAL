; What CDAL Companion's uninstaller does besides removing the app (bundle.windows.nsis.installerHooks in tauri.conf.json).
; Automatic CDAL updates are a Windows task that belongs to CDAL in the game, not to this app, so removing the app
; leaves it. Ask the player, so it isn't a surprise. tools/update-data.ps1 makes the task and has the same name for it.
; Save this file as UTF-8 with a byte order mark: makensis reads it as the PC's own code page without one.

!ifndef CDAL_TASK
  !define CDAL_TASK "CDAL data update"
!endif

!macro NSIS_HOOK_POSTUNINSTALL
  ; Not in an update, and not when the setup runs the old uninstaller before it installs again: that one runs in place,
  ; while an uninstall the player started runs from a copy in the Temp folder.
  ${If} $UpdateMode <> 1
  ${AndIf} $PassiveMode <> 1
  ${AndIfNot} ${Silent}
  ${AndIf} $EXEDIR != $INSTDIR
    nsExec::Exec '"$SYSDIR\schtasks.exe" /Query /TN "${CDAL_TASK}"'
    Pop $R7
    ${If} $R7 == 0
      ; The languages of bundle.windows.nsis.languages. LangString can't be used inside a section.
      ${Select} $LANGUAGE
        ${Case} 1036 ; French
          StrCpy $R8 "CDAL Companion est supprimé. CDAL n’en fait pas partie et reste tel quel.$\r$\n$\r$\nLes mises à jour automatiques de CDAL sont encore activées : une tâche Windows lance PowerShell pour chercher de nouvelles données pour votre version du jeu. Les désactiver ?"
          StrCpy $R9 "Windows n’a pas supprimé la tâche. Supprimez $\"${CDAL_TASK}$\" dans le Planificateur de tâches."
        ${Case} 1031 ; German
          StrCpy $R8 "CDAL Companion ist entfernt. CDAL selbst gehört nicht dazu und bleibt unverändert.$\r$\n$\r$\nAutomatische CDAL-Updates sind noch an: Eine Windows-Aufgabe startet PowerShell und sucht nach neuen Daten für deine Spielversion. Ausschalten?"
          StrCpy $R9 "Windows hat die Aufgabe nicht entfernt. Lösch $\"${CDAL_TASK}$\" in der Aufgabenplanung."
        ${Case} 1034 ; Spanish
          StrCpy $R8 "CDAL Companion se ha quitado. CDAL no forma parte de él y no cambia.$\r$\n$\r$\nLas actualizaciones automáticas de CDAL siguen activadas: una tarea de Windows inicia PowerShell para buscar datos nuevos para tu versión del juego. ¿Desactivarlas?"
          StrCpy $R9 "Windows no quitó la tarea. Borra $\"${CDAL_TASK}$\" en el Programador de tareas."
        ${Case} 2052 ; SimpChinese
          StrCpy $R8 "CDAL Companion 已移除。CDAL 本身不属于它，不会改变。$\r$\n$\r$\nCDAL 自动更新仍处于开启状态：一个 Windows 任务会启动 PowerShell，检查你的游戏版本是否有新数据。要关闭吗？"
          StrCpy $R9 "Windows 未能删除该任务。请在任务计划程序中删除 $\"${CDAL_TASK}$\"。"
        ${Case} 1041 ; Japanese
          StrCpy $R8 "CDAL Companion を削除しました。CDAL 本体は別のもので、変更されません。$\r$\n$\r$\nCDAL の自動アップデートはまだオンです。Windows のタスクが PowerShell を起動し、ゲームバージョンの新しいデータを確認します。オフにしますか？"
          StrCpy $R9 "Windows がタスクを削除できませんでした。タスク スケジューラで $\"${CDAL_TASK}$\" を削除してください。"
        ${Case} 1042 ; Korean
          StrCpy $R8 "CDAL Companion을 제거했어요. CDAL은 별개라서 바뀌지 않아요.$\r$\n$\r$\nCDAL 자동 업데이트가 아직 켜져 있어요. Windows 작업이 PowerShell을 실행해 게임 버전의 새 데이터를 확인해요. 끌까요?"
          StrCpy $R9 "Windows가 작업을 삭제하지 못했어요. 작업 스케줄러에서 $\"${CDAL_TASK}$\" 작업을 삭제하세요."
        ${Default}
          StrCpy $R8 "CDAL Companion is removed. CDAL itself is not part of it and isn't changed.$\r$\n$\r$\nAutomatic CDAL updates are still on: a Windows task starts PowerShell to check for new data for your game version. Turn them off?"
          StrCpy $R9 "Windows didn't remove the task. Delete $\"${CDAL_TASK}$\" in Task Scheduler (Task Scheduler Library)."
      ${EndSelect}
      MessageBox MB_YESNO|MB_ICONQUESTION "$R8" /SD IDNO IDNO cdal_task_done
      nsExec::Exec '"$SYSDIR\schtasks.exe" /Delete /TN "${CDAL_TASK}" /F'
      Pop $R7
      ${If} $R7 != 0
        MessageBox MB_OK|MB_ICONEXCLAMATION "$R9" /SD IDOK
      ${EndIf}
      cdal_task_done:
    ${EndIf}
  ${EndIf}
!macroend
