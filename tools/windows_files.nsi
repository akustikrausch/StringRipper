; Compile beside the package builder's payload.nsh and payload\ directory.
Unicode true
RequestExecutionLevel user
!include "nsDialogs.nsh"
!include "LogicLib.nsh"
!define LEAF "${VERSION}-${BUILD}"

Name "StringRipper ${LEAF} (Windows x64 file edition)"
OutFile "${OUTPUT}"
BrandingText "StringRipper | Windows x64 file edition"
InstallButtonText "Install files"
ShowInstDetails show
AutoCloseWindow false
SetCompressor lzma
SetDateSave off
Page custom ChooseParent ValidateParent
Page instfiles

Var Parent
Var ParentEdit
Var Destination

Function .onInit
    IfSilent 0 interactive
    SetErrorLevel 1
    Quit
interactive:
    StrCpy $Parent "$LOCALAPPDATA\Programs\StringRipper"
FunctionEnd

Function Preview
    Pop $0
    ${NSD_GetText} $ParentEdit $Parent
    StrCpy $0 $Parent 1 -1
    ${If} $0 == "\"
        StrCpy $INSTDIR "$Parent${LEAF}"
    ${Else}
        StrCpy $INSTDIR "$Parent\${LEAF}"
    ${EndIf}
    ${NSD_SetText} $Destination "$INSTDIR"
FunctionEnd

Function ChooseParent
    nsDialogs::Create 1018
    Pop $0
    ${If} $0 == error
        MessageBox MB_OK|MB_ICONSTOP "Could not open the installation page."
        SetErrorLevel 1
        Quit
    ${EndIf}

    ${NSD_CreateLabel} 0 0 100% 21u "Install StringRipper ${LEAF} for this user. Setup copies files only. Nothing starts automatically."
    Pop $0
    ${NSD_CreateLabel} 0 24u 100% 11u "Parent folder on a local drive"
    Pop $0
    ${NSD_CreateText} 0 36u 100% 14u "$Parent"
    Pop $ParentEdit
    ${NSD_CreateLabel} 0 58u 100% 11u "New installation folder"
    Pop $0
    ${NSD_CreateText} 0 70u 100% 14u ""
    Pop $Destination
    SendMessage $Destination ${EM_SETREADONLY} 1 0
    ${NSD_CreateLabel} 0 94u 100% 36u "The installation folder must be new, even for a reinstall. Choose another parent to keep an existing copy. Select Install files to continue."
    Pop $0
    ${NSD_OnChange} $ParentEdit Preview
    Push $ParentEdit
    Call Preview
    ${NSD_SetFocus} $ParentEdit
    nsDialogs::Show
FunctionEnd

Function ValidateParent
    Push $ParentEdit
    Call Preview
    ; Leave room for the package files and the GUI's data folder under MAX_PATH.
    StrLen $0 $INSTDIR
    ${If} $0 > 220
        MessageBox MB_OK|MB_ICONEXCLAMATION "Choose a shorter path. The installation folder may have up to 220 characters."
        Abort
    ${EndIf}

    StrCpy $0 $Parent 2 1
    StrCmp $0 ":\" 0 invalid
    StrCpy $0 $Parent 3
    System::Call 'kernel32::GetDriveTypeW(w r0) i .r1'
    ${If} $1 != 2
    ${AndIf} $1 != 3
    ${AndIf} $1 != 6
        Goto invalid
    ${EndIf}

    ; Check each component before descending through it. Reject reparse points.
    StrCpy $1 3
    StrCpy $3 ""
loop:
    StrCpy $2 $Parent 1 $1
    ${If} $2 == ""
    ${AndIf} $3 == ""
        Goto check_target
    ${EndIf}
    ${If} $2 == ""
    ${OrIf} $2 == "\"
        StrCmp $3 "" invalid
        StrCmp $3 "." invalid
        StrCmp $3 " " invalid
        System::Call 'kernel32::GetFileAttributesW(w r0) i .r4 ?e'
        Pop $5
        ${If} $4 == -1
            ${If} $5 != 2
            ${AndIf} $5 != 3
                Goto invalid
            ${EndIf}
        ${Else}
            IntOp $4 $4 & 0x410
            IntCmp $4 16 0 invalid invalid
        ${EndIf}
        StrCmp $2 "" check_target
        StrCpy $3 ""
    ${Else}
        StrCmp $2 ":" invalid
        StrCmp $2 "/" invalid
        StrCmp $2 "*" invalid
        StrCmp $2 "?" invalid
        StrCmp $2 '"' invalid
        StrCmp $2 "<" invalid
        StrCmp $2 ">" invalid
        StrCmp $2 "|" invalid
        StrCpy $3 $2
    ${EndIf}
    StrCpy $0 "$0$2"
    IntOp $1 $1 + 1
    Goto loop

invalid:
    MessageBox MB_OK|MB_ICONEXCLAMATION "Use an absolute local path such as D:\Apps\StringRipper. Choose ordinary folders without links or junctions."
    Abort

check_target:
    StrCpy $0 $INSTDIR
    System::Call 'kernel32::GetFileAttributesW(w r0) i .r1'
    ${If} $1 != -1
        MessageBox MB_OK|MB_ICONEXCLAMATION "Already exists: $INSTDIR$\r$\nChoose a different parent. Even an empty installation folder cannot be reused."
        Abort
    ${EndIf}
FunctionEnd

Section
    ClearErrors
    StrLen $0 $Parent
    ${If} $0 > 3
        CreateDirectory "$Parent"
        IfErrors install_failed
    ${EndIf}
    ; Only one installer can create this leaf, even after a successful preview.
    StrCpy $0 $INSTDIR
    System::Call 'kernel32::CreateDirectoryW(w r0, p 0) i .r1'
    StrCmp $1 1 0 install_failed

    SetOverwrite off
    ClearErrors
    !include "payload.nsh"
    IfErrors install_failed
    DetailPrint "Installed in $INSTDIR"
    DetailPrint "Open StringRipper.exe when ready. See docs\windows-setup.md for manual removal."
    Goto done

install_failed:
    SetErrorLevel 2
    MessageBox MB_OK|MB_ICONSTOP "Installation failed. Check access, free space and whether the target already exists.$\r$\nLeave any partial files in place and retry in a fresh folder.$\r$\n$INSTDIR"
    Abort
done:
SectionEnd
