R=/workspace/work/ux-int/docs/design/layouts
A=/workspace/work/uxart
O=/workspace/work/ux01/evidence/compare
c(){ # name ref actual label
  convert \( "$2" -resize 960x600! -gravity north -background '#333' -splice 0x28 -fill white -pointsize 18 -annotate +0+4 "APPROVED: $(basename $2)" \) \
          \( "$3" -resize 960x600! -gravity north -background '#333' -splice 0x28 -fill white -pointsize 18 -annotate +0+4 "ACTUAL ($4): $(basename $3)" \) +append -quality 82 "$O/$1.jpg"; }
c HOME-01_empty $R/HOME-01-Overview.png $A/base-cdi/ui-selftest/HOME-01_en-dark_1600x1000.png win32
c HOME-01_populated $R/HOME-01-Overview.png $A/base-cdi/ui/HOME-01_en-dark_1600x1000_fixture-populated.png headless
c HOME-01_fa-light $R/variants/fa-light/HOME-01-Overview.png $A/base-cdi/ui-selftest/HOME-01_fa-light_1600x1000.png win32
c AUTH-01 $R/AUTH-01-Sign-in-Register.png $A/base-cdi/ui-selftest/AUTH-01_en-dark_1600x1000.png win32
c AUTH-02 $R/AUTH-02-Recovery-Session.png $A/base-cdi/ui-selftest/AUTH-02_en-light_1600x1000.png win32
c AUTH-03 $R/AUTH-03-Workspace-Chooser.png $A/base-cdi/ui-selftest/AUTH-03_en-dark_1600x1000.png win32
c SET-01 $R/SET-01-General-Appearance.png $A/base-cdi/ui-selftest/SET-01_en-dark_1600x1000.png win32
c SET-01_fa-light $R/variants/fa-light/SET-01-General-Appearance.png $A/base-cdi/ui-selftest/SET-01_fa-light_1600x1000.png win32
c SET-02 $R/SET-02-Packages-Resources.png $A/base-cdi/ui-selftest/SET-02_en-dark_1600x1000.png win32
c SET-05 $R/SET-05-Updates-Diagnostics.png $A/base-cdi/ui/SET-05_en-dark_1600x1000_fixture-available.png headless
c LIB-01 $R/components/LIB-01-Component-Library-Dark.png $A/base-cdi/ui-selftest/LIB-01_en-dark_1600x1000.png win32
c PLAN-01 $R/PLAN-01-Content-Board.png $A/base-cdi/ui-window-w01/W01-PLAN-01_populated_en-dark_1600x1000.png win32
c PLAN-01_fa-light $R/variants/fa-light/PLAN-01-Content-Board.png $A/base-cdi/ui-window-w01/W01-PLAN-01_populated_fa-light_1600x1000.png win32
c PLAN-04 $R/PLAN-04-Content-Detail.png $A/base-cdi/ui-window-w01/W01-PLAN-04_detail_en-dark_1600x1000.png win32
c PLAN-02 $R/PLAN-02-Calendar.png $A/cal-w03a/ui-window-w03a/W03A-PLAN-02_populated_en-dark_1600x1000.png win32
c PLAN-02_fa-dark $R/variants/fa-dark/PLAN-02-Calendar.png $A/cal-w03a/ui-window-w03a/W03A-PLAN-02_populated_fa-dark_1600x1000.png win32
c PLAN-02_month $R/PLAN-02-Calendar.png $A/cal-w03a/ui/W03A_PLAN-02_populated-month_en-dark_1600x1000.png headless
c DIR-03 $R/DIR-03-Director-Scene-Editor.png $A/dir-win/studio/window/DS-WIN_studio_en-dark_1600x1000.png win32
c DIR-03_fa-light $R/variants/fa-light/DIR-03-Director-Scene-Editor.png $A/dir-win/studio/window/DS-WIN_studio_fa-light_1600x1000.png win32
c SUB-01 $R/SUB-01-Subtitle-Project-Chooser.png $A/sub-win/ss-ev/SS22_projects_en-dark_1600x1000.png headless
c SUB-02 $R/SUB-02-Subtitle-Studio.png $A/sub-win/ss-ev/window/SS-WIN_studio_en-dark_1600x1000.png win32
c SUB-02_fa-dark $R/variants/fa-dark/SUB-02-Subtitle-Studio.png $A/sub-win/ss-ev/window/SS-WIN_studio_fa-dark_1600x1000.png win32
c SUB-03 $R/SUB-03-Template-Catalog.png $A/sub-win/ss-ev/SS12_templates_en-dark_1600x1000.png headless
c SUB-04 $R/SUB-04-Export-Review.png $A/sub-win/ss-ev/window/SS-WIN_export_en-dark_1600x1000.png win32
c MEDIA-01 $R/MEDIA-01-Media-Library.png $A/media-win/ui-media/MA-LIB_en-dark_1600x1000.png win32
c MEDIA-02 $R/MEDIA-02-Asset-Detail-Preview.png $A/media-win/ui-media/MA-PROV_en-dark_1600x1000.png win32
c OV-10 $R/shared/OV-10-Transcription-Setup-Model-Selection.png $A/media-win/ui-media/MA-TX_en-dark_1600x1000.png win32
c OV-03 $R/shared/OV-03-Job-Center-Notifications.png $A/media-win/ui-media/MA-RUN_fa-dark_1600x1000_OV-03.png win32
c AGENT-01 $R/AGENT-01-AI-Agent-Workspace.png $A/agent-qa03/qa03-connected/Q0_int01-o1/after-next-send_en-dark_1600x1000.png win32
c AGENT-01_fa-light $R/AGENT-01-AI-Agent-Workspace.png $A/agent-qa03/qa03-connected/Q0_int01-o1/after-next-send_fa-light_1600x1000.png win32
c OV-01 $R/shared/OV-01-Contextual-Agent-Dock.png $A/base-cdi/ui/OV-01_en-dark_1600x1000_dock.png headless
c OV-05 $R/shared/OV-05-Resource-Install-Missing-Pack.png $A/base-cdi/ui/OV-05_en-dark_1600x1000_fixture.png headless
