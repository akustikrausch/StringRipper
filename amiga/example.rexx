/* Run with RX example.rexx RAM:input.txt RAM:links.tsv */
parse arg source dest
if source = '' | dest = '' then do
    say 'usage: RX example.rexx RAM:input.txt RAM:links.tsv'
    exit 10
end
if ~show('P', 'STRINGRIPPER') then do
    say 'Open StringRipper first.'
    exit 10
end

options results
address STRINGRIPPER
'ARCHIVE AUTO'
if rc ~= 0 then exit rc
'MODE ASCII'
if rc ~= 0 then exit rc
'FIND'
if rc ~= 0 then exit rc
'FILTER'
if rc ~= 0 then exit rc
'SCAN' source
if rc ~= 0 then exit rc
do forever
    'STATUS'
    if rc ~= 0 then exit rc
    parse var result state visible '/' rest
    if state ~= 'RUNNING' then leave
    if show('L', 'rexxsupport.library') then call delay 4
    else address command 'Wait 1'
end
say result
if state = 'CANCELLED' | state = 'LIMIT' then exit 5
if state ~= 'DONE' then exit 10
if visible > 0 then do
    'MEMBER 1'
    if rc ~= 0 then exit rc
    if result ~= '' then say 'Member' result
    'INFO 1'
    if rc ~= 0 then exit rc
    parse var result pos '09'x size
    if size > 240 then do
        'PART 1 0 240'
        if rc ~= 0 then exit rc
        say 'Byte' pos 'Preview of' size 'bytes' result
    end
    else do
        'GET 1'
        if rc ~= 0 then exit rc
        say result
    end
end
'EXPORT' dest
exit rc
