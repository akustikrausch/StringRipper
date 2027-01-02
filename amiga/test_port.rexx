/* sr-fixture-217 */
/* From a fresh window, run RX RAM:test_port.rexx RAM:new.tsv */
parse arg dest
if dest = '' then exit 10
if ~show('P', 'STRINGRIPPER') then do
    say 'STRINGRIPPER unavailable'
    exit 10
end
options results
address STRINGRIPPER
'STATUS'
if rc ~= 0 | word(result, 1) ~= 'IDLE' then exit 10
'CANCEL'
if rc ~= 5 then exit 10
'ARCHIVE AUTO'
if rc ~= 0 then exit 10
'MODE ASCII'
if rc ~= 0 then exit 10
'CASE ON'
if rc ~= 0 then exit 10
needle = 'sr-fixture-' || '217'
'FIND' needle
if rc ~= 0 then exit 10
'SCAN RAM:test_port.rexx'
if rc ~= 0 then exit 10
do 20
    'STATUS'
    if rc ~= 0 then exit 10
    if word(result, 1) ~= 'RUNNING' then leave
    address command 'Wait 1'
end
if word(result, 1) ~= 'DONE' | word(result, 2) ~= '1/1' then exit 10
'FILTER hide'
if rc ~= 0 then exit 10
'GET 1'
if rc ~= 10 then exit 10
'FILTER'
if rc ~= 0 then exit 10
'GET 1'
if rc ~= 0 | result ~= ('3' || '09'x || needle) then exit 10
'EXPORT' dest
if rc ~= 0 then exit 10
'EXPORT' dest
if rc ~= 10 then exit 10
say 'StringRipper port test passed'
exit 0
