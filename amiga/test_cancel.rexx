/* Run against the two members of the local Wait.zip fixture. */
parse arg dir
if dir = '' then exit 10
if right(dir,1) ~= ':' & right(dir,1) ~= '/' then dir = dir || '/'
if ~show('P','STRINGRIPPER') then exit 10
options results
address STRINGRIPPER
'MODE ASCII'
if rc ~= 0 then exit 10
'ARCHIVE AUTO'
if rc ~= 0 then exit 10
'CASE OFF'
if rc ~= 0 then exit 10
'FILTER'
if rc ~= 0 then exit 10
'REGEX Rose[0-9]+'
if rc ~= 0 then exit 10
'SCAN' dir || 'Wait.zip'
if rc ~= 0 then exit 10
do 100
    'CURRENT'
    if rc ~= 0 then exit 10
    if result = 'Slow.txt' then leave
end
if result ~= 'Slow.txt' then exit 10
'STATUS'
say result
if word(result,1) ~= 'RUNNING' | word(result,2) ~= '1/1' then exit 10
'SCAN' dir || 'Letters'
if rc ~= 10 then exit 10
'REGEX [0-9]+'
if rc ~= 10 then exit 10
'ARCHIVE RAW'
if rc ~= 10 then exit 10
'EXPORT' dir || 'blocked.tsv'
if rc ~= 10 then exit 10
'GET 2'
if rc ~= 10 then exit 10
'FILTER 21'
if rc ~= 0 then exit 10
'FILTER'
if rc ~= 0 then exit 10
'CANCEL'
if rc ~= 0 then exit 10
'STATUS'
say result
if word(result,1) ~= 'CANCELLED' | word(result,2) ~= '1/1' then exit 10
'GET 1'
if rc ~= 0 | result ~= ('0' || '09'x || 'Rose12') then exit 10
'EXPORT' dir || 'partial.tsv'
if rc ~= 0 then exit 10
'SCAN' dir || 'Garden.zip'
if rc ~= 0 then exit 10
do 20
    'STATUS'
    if rc ~= 0 then exit 10
    if word(result,1) ~= 'RUNNING' then leave
    address command 'Wait 1'
end
say result
if word(result,1) ~= 'DONE' | word(result,2) ~= '3/3' then exit 10
say 'StringRipper cancel and restart passed'
exit 0
