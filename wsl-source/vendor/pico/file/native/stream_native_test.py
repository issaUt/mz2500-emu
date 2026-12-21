from pathlib import Path
import sys,subprocess,tempfile,struct,json,os
helper=Path(sys.argv[1]).resolve();windows=sys.platform=='win32' or helper.suffix.lower()=='.exe'
w=Path.cwd()
checks=0
with tempfile.TemporaryDirectory(prefix='stream-native-',dir=str(w) if windows else None) as td:
 root=Path(td);data=bytes(i%251 for i in range(8193));(root/'data.bin').write_bytes(data);(root/'empty').touch()
 name=subprocess.check_output(['wslpath','-w',str(root)],text=True).strip() if windows and sys.platform!='win32' else str(root)
 p=subprocess.Popen([str(helper),'--root',name],stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=subprocess.PIPE)
 try:
  ticket=0;generation=0
  def request(op,body=b'',use_id=None,expected=0):
   global ticket,checks
   if use_id is None:ticket+=1;ident=ticket
   else:ident=use_id
   payload=struct.pack('<BBHI',1,0,0,generation)+body;frame=struct.pack('<IIHH',1,ident,0x4649,op)+payload
   p.stdin.write(struct.pack('<H',len(frame))+frame);p.stdin.flush();head=p.stdout.read(2);assert len(head)==2,p.stderr.read()
   n=struct.unpack('<H',head)[0];reply=p.stdout.read(n);assert reply[:12]==frame[:12] and len(reply)==n
   status=struct.unpack_from('<H',reply,12)[0];assert status==expected,(op,status,expected);checks+=1;return reply[14:]
  info=request(1);generation=struct.unpack_from('<I',info,4)[0];assert struct.unpack_from('<I',info,40)[0]&0x400
  body=struct.pack('<IH',7,8)+b'data.bin';reply=request(2,body);token=reply[12:20]
  for length in (1,511,512,513,8193):
   reply=request(50,token+struct.pack('<II',0,length));stream_id=ticket
   assert reply[12:]==struct.pack('<BBHI',1,0,512,length)
   got=bytearray();offset=0
   while offset<length:
    chunk=request(51,token+struct.pack('<I',offset),use_id=stream_id);n=min(512,length-offset);assert len(chunk)==n;got+=chunk
    request(51,token+struct.pack('<I',offset),use_id=stream_id,expected=13) # Repeated offset never replays data.
    request(1) # Ordinary FILE management interleaves without consuming stream state.
    offset+=n
   assert got==data[:length]
   request(52,token,use_id=stream_id)
   request(51,token+struct.pack('<I',offset),use_id=stream_id,expected=1)
  request(50,token+struct.pack('<II',8190,4),expected=8)
  reply=request(3,token+struct.pack('<IH',0,116));assert reply[12:]==data[:116]
  request(50,token+struct.pack('<II',0,8193));stream_id=ticket
  assert request(51,token+struct.pack('<I',0),use_id=stream_id)==data[:512]
  request(52,token,use_id=stream_id);request(4,token)
  opened=request(2,struct.pack('<IH',8,5)+b'empty');empty_token=opened[12:20]
  opened=request(50,empty_token+struct.pack('<II',0,0));stream_id=ticket;assert len(opened)==20
  request(52,empty_token,use_id=stream_id);request(4,empty_token)
  p.stdin.close();assert p.wait(timeout=10)==0,p.stderr.read()
 finally:
  if p.poll() is None:p.terminate();p.wait(timeout=5)
report=dict(passed=True,windows=windows,checks=checks,raw_stream_sizes=[1,511,512,513,8193],interleaved_management=True,duplicate_offset_rejected=True,abort=True,empty=True,legacy_read=True)

print(json.dumps(report))
