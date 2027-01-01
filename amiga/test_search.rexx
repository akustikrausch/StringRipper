/* Run on the files from test_search.py --make. Use a fresh drawer. */
parse arg dir
if dir = '' then exit 10
if right(dir,1) ~= ':' & right(dir,1) ~= '/' then dir = dir || '/'
if ~show('P','STRINGRIPPER') then exit 10
options results
address STRINGRIPPER
tab = '09'x
'ARCHIVE AUTO'
if rc ~= 0 | result ~= 'AUTO' then exit 10
'MODE ASCII'
if rc ~= 0 then exit 10
'FILTER'
if rc ~= 0 then exit 10
'CASE OFF'
if rc ~= 0 then exit 10
'REGEX Rose[0-9]+'
if rc ~= 0 then exit 10
'REGEX ['
if rc ~= 10 then exit 10
'SCAN' dir || 'Garden.zip'
if rc ~= 0 then exit 10
call done '3/3'
'MEMBER 2'
if rc ~= 0 | result ~= ('2' || tab || 'Night.txt') then exit 10
'GET 2'
if rc ~= 0 | result ~= ('0' || tab || 'Rose45') then exit 10
'FILTER 79'
if rc ~= 0 then exit 10
'MEMBER 1'
if rc ~= 0 | result ~= ('3' || tab || 'Notes/Blue.txt') then exit 10
'GET 1'
if rc ~= 0 | result ~= ('2' || tab || 'Rose79') then exit 10
'EXPORT' dir || 'rx-one.tsv'
if rc ~= 0 then exit 10
'EXPORT' dir || 'rx-one.tsv'
if rc ~= 10 then exit 10
'FILTER'
if rc ~= 0 then exit 10
'SCAN' dir || 'Check.zip'
if rc ~= 0 then exit 10
call done '0/0','BAD ARCHIVE'
'GET 1'
if rc ~= 10 then exit 10
'FIND'
if rc ~= 0 then exit 10
'SCAN' dir || 'Long'
if rc ~= 0 then exit 10
call done '1/1'
'GET 1'
if rc ~= 0 then exit 10
if length(result) ~= 8902 then exit 10
if left(result,5) ~= ('4091' || tab) | right(result,8) ~= 'bark/end' then exit 10
say 'GET returned' length(result) 'bytes'
value = substr(result,6)
'INFO 1'
if rc ~= 0 | result ~= ('4091' || tab || '8897') then exit 10
do fromByte = 0 to 8896 by 2048
    'PART 1' fromByte 2048
    if rc ~= 0 then exit 10
    size = min(2048,8897-fromByte)
    if ~(result == substr(value,fromByte+1,size)) then exit 10
end
'PART 1 8897 1'
if rc ~= 10 then exit 10
say 'INFO and PART match'
'MEMBER 1'
if rc ~= 0 | result ~= '' then exit 10
'EXPORT' dir || 'rx-long.tsv'
if rc ~= 0 then exit 10
'FIND Herb'
if rc ~= 0 then exit 10
'SCAN' dir || 'Many'
if rc ~= 0 then exit 10
call done '513/513'
'GET 513'
if rc ~= 0 | result ~= ('2560' || tab || 'Herb') then exit 10
'GET 514'
if rc ~= 10 then exit 10
'MEMORY'
if rc ~= 0 then exit 10
say 'Result memory' result
parse var result used '/' budget 'bytes'
if used <= 0 | used > budget then exit 10
'CURRENT'
if rc ~= 0 | result ~= '' then exit 10
'CANCEL'
if rc ~= 5 then exit 10
say 'StringRipper search test passed'
exit 0

done:
    parse arg expected, state
    if state = '' then state = 'DONE'
    do 30
        'STATUS'
        if rc ~= 0 then exit 10
        if word(result,1) ~= 'RUNNING' then leave
        address command 'Wait 1'
    end
    say result
    if subword(result,1,words(state)) ~= state then exit 10
    if word(result,1 + words(state)) ~= expected then exit 10
    return
