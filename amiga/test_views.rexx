/* Run once with a fresh test_search.py drawer and the 68k window. */
parse arg dir
if dir = '' then exit 10
if right(dir,1) ~= ':' & right(dir,1) ~= '/' then dir = dir || '/'
if ~show('P','STRINGRIPPER') then exit 10
options results
address STRINGRIPPER
'CLEAR'
if rc ~= 0 | word(result,1) ~= 'IDLE' then exit 10
'PAUSE'
if rc ~= 5 then exit 10
'MODE ASCII'
if rc ~= 0 then exit 10
'CASE OFF'
if rc ~= 0 then exit 10
'ARCHIVE AUTO'
if rc ~= 0 then exit 10
'FILTER'
if rc ~= 0 then exit 10
'SCOPE VALUE'
if rc ~= 0 then exit 10
'FIND'
if rc ~= 0 then exit 10
'DEMO'
if rc ~= 0 then exit 10
call done '8/8'
'UNIQUE ON'
if rc ~= 0 | word(result,2) ~= '6/8' then exit 10
'COUNT 3'
if rc ~= 0 | result ~= '2' then exit 10
'FILTER park'
if rc ~= 0 | word(result,2) ~= '3/8' then exit 10
'ORDER VALUE'
if rc ~= 0 then exit 10
'GET 1'
if rc ~= 0 | result ~= ('444' || '09'x || 'https://park.test/trails/east') then exit 10
'EXPORTJSON' dir || 'Park.json'
if rc ~= 0 then exit 10
'EXPORTCSV' dir || 'Park.csv'
if rc ~= 0 then exit 10
'EXPORTTXT' dir || 'Park.txt'
if rc ~= 0 then exit 10
'EXPORTTXT' dir || 'Park.txt'
if rc ~= 10 then exit 10
'ORDER INPUT'
if rc ~= 0 then exit 10
'UNIQUE OFF'
if rc ~= 0 | word(result,2) ~= '4/8' then exit 10
'FILTER'
if rc ~= 0 | word(result,2) ~= '8/8' then exit 10
'REGEX Rose[0-9]+'
if rc ~= 0 then exit 10
'SAVEPRESET' dir || 'Rose.srp'
if rc ~= 0 then exit 10
'FIND'
if rc ~= 0 then exit 10
'LOADPRESET' dir || 'Rose.srp'
if rc ~= 0 then exit 10
'LOADPRESET' dir || 'Letters'
if rc ~= 10 then exit 10
'STATUS'
if rc ~= 0 | word(result,2) ~= '8/8' then exit 10
'SCAN' dir || 'Wait.zip'
if rc ~= 0 then exit 10
'PAUSE'
if rc ~= 0 | word(result,1) ~= 'PAUSED' then exit 10
held = result
say held
address command 'Wait 1'
'STATUS'
if rc ~= 0 | result ~= held then exit 10
say result
'SCAN' dir || 'Letters'
if rc ~= 10 then exit 10
'RESUME'
if rc ~= 0 | word(result,1) ~= 'RUNNING' then exit 10
call done '2/2'
'SCAN' dir || 'Wait.zip'
if rc ~= 0 then exit 10
'PAUSE'
if rc ~= 0 | word(result,1) ~= 'PAUSED' then exit 10
'CANCEL'
if rc ~= 0 | word(result,1) ~= 'CANCELLED' then exit 10
say result
'SCAN' dir || 'Garden.zip'
if rc ~= 0 then exit 10
call done '3/3'
'SCOPE FILE'
if rc ~= 0 then exit 10
'FILTER night'
if rc ~= 0 | word(result,2) ~= '1/3' then exit 10
'MEMBER 1'
if rc ~= 0 | result ~= ('2' || '09'x || 'Night.txt') then exit 10
'EXPORTJSON' dir || 'Night.json'
if rc ~= 0 then exit 10
'SCOPE VALUE'
if rc ~= 0 | word(result,2) ~= '0/3' then exit 10
'FILTER'
if rc ~= 0 | word(result,2) ~= '3/3' then exit 10
say 'StringRipper views and resume passed'
exit 0

done:
    parse arg expected
    /* A real-time 68000 may need minutes for the compressed member. */
    do 1200
        'STATUS'
        if rc ~= 0 then exit 10
        if word(result,1) ~= 'RUNNING' then leave
        address command 'Wait 1'
    end
    say result
    if word(result,1) ~= 'DONE' | word(result,2) ~= expected then exit 10
    return
