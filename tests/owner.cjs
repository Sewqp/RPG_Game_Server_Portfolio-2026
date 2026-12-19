// Local-only test. Starts an Express router with test DB/Redis handles; no application services.
const assert=require('node:assert/strict'), path=require('node:path'), fs=require('node:fs');
const {once}=require('node:events'), {spawn}=require('node:child_process');
const {createInterface}=require('node:readline'), net=require('node:net');
const {setTimeout:sleep}=require('node:timers/promises');
const req=require('node:module').createRequire(path.resolve(__dirname,'../node_server/server.js'));
const [mp,rp,exe]=process.argv.slice(2);
assert(+mp>10000 && +rp>10000 && process.env.QA_TEST_PW);
const mysql=req('mysql2/promise'), Redis=req('ioredis'), express=req('express');
const pool=mysql.createPool({host:'127.0.0.1',port:+mp,user:'root',password:process.env.QA_TEST_PW,connectionLimit:1});
const redis=new Redis({host:'127.0.0.1',port:+rp});
for (const [f,exports] of Object.entries({'./db':pool,'./redis':redis,'./logger':{info(){},error(){}}})) {
    const id=req.resolve(f);require.cache[id]={id,filename:id,loaded:true,exports};
}
let child,http; const sockets=[];
async function test(){
    const sql=async q=>(await pool.query(q))[0];
    await sql("CREATE DATABASE test_owner");await sql("USE test_owner");
    await sql('CREATE TABLE users(user_id BIGINT UNSIGNED PRIMARY KEY AUTO_INCREMENT,username VARCHAR(30) UNIQUE,password_hash VARCHAR(60))');
    await sql("CREATE TABLE `character` (character_id BIGINT UNSIGNED PRIMARY KEY)");
    await sql("INSERT INTO `character` VALUES (1),(2)");
    await sql('CREATE TABLE character_stat(character_id BIGINT UNSIGNED PRIMARY KEY,level INT,hp_max INT,hp INT,mp_max INT,mp INT,is_alive INT,last_map_id INT)');
    await sql('INSERT INTO character_stat VALUES(1,2,100,100,10,8,1,27),(2,1,100,90,10,5,1,27)');
    await sql(fs.readFileSync(path.join(__dirname,'../DB/character_owner.sql'),'utf8'));
    const app=express();app.use(express.json());app.use(req('./routes/auth'));
    http=app.listen(0,'127.0.0.1');await once(http,'listening');
    const api=async(route,body,token,expected=200)=>{
        const r=await fetch('http://127.0.0.1:'+http.address().port+'/auth/'+route,{
            method:'POST',headers:{'Content-Type':'application/json',...(token?{authorization:'Bearer '+token}:{})},
            body:JSON.stringify(body)});
        assert.equal(r.status,expected,route+' returned '+r.status);
        return r.ok ? r.json() : null;
    };
    const info={username:'local_owner',password:require('node:crypto').randomBytes(12).toString('hex')};
    await api('register',info,null,201);
    await sql('INSERT INTO character_owner VALUES (1,1)');
    const login=async()=>(await api('login',info)).token;
    const token=await login(), issue=async(t,id='1',status=200)=>api('stat-ticket',{characterId:id},t,status);
    await issue(null,'1',401);await issue(token,'2',403);await issue(token,'18446744073709551616',400);
    console.log('HTTP login=ok unauthenticated=401 unowned=403 bad_id=400');
    child=spawn(exe,[mp,rp],{stdio:['pipe','pipe','inherit'],windowsHide:true});
    const reader=createInterface({input:child.stdout})[Symbol.asyncIterator]();
    const read=async()=>{const {value}=await reader.next();assert(value);return value};
    const cmd=async word=>{child.stdin.write(word+'\n');assert.equal(await read(),'OK '+word)};
    console.log(await read());const port=Number((await read()).split(' ')[1]);assert(port>0);
    async function connect(game=false){
        const s=net.createConnection({host:'127.0.0.1',port});sockets.push(s);
        await once(s,'connect');await cmd('accept');
        const it=s[Symbol.asyncIterator]();let buf=Buffer.alloc(0);
        return async msg=>{
            s.write(msg);
            while(buf.length<4||buf.length<buf.readUInt16LE()){
                const {value}=await it.next();assert(value);buf=Buffer.concat([buf,value]);
            }
            const res=buf.subarray(0,buf.readUInt16LE());buf=buf.subarray(res.length);
            if(game)return res;
            if(res.readUInt16LE(2)===1011){assert.equal(res.length,4);return 'denied'}
            assert.equal(res.readUInt16LE(2),1003);assert.equal(res.length,37);
            assert.equal(res.readBigUInt64LE(4),1n);return res.readUInt32LE(20);
        };
    }
    const q=(ticket,id=1)=>{const b=Buffer.alloc(44);b.writeUInt16LE(44);b.writeUInt16LE(1010,2);b.writeBigUInt64LE(BigInt(id),4);if(ticket)Buffer.from(ticket,'hex').copy(b,12);return b};
    const a=await connect(), b=await connect();
    assert.equal(await a(q()),'denied');
    const direct=Buffer.alloc(37);direct.writeUInt16LE(37);direct.writeUInt16LE(1003,2);direct.writeBigUInt64LE(1n,4);direct.writeUInt32LE(99,20);
    assert.equal(await a(direct),'denied');
    const expiring=(await issue(token)).ticket;
    const ticketTTL=await redis.ttl('stat_ticket:'+expiring);assert(ticketTTL>0 && ticketTTL<=30);
    await redis.expire('stat_ticket:'+expiring,0);
    assert.equal(await b(q(expiring)),'denied');
    console.log('TICKET ttl_at_most_30s=true forced_expiry=denied');
    const {ticket}=await issue(token);
    assert.equal(await b(q(ticket,2)),'denied');
    assert.equal(await a(q(ticket)),100);assert.equal(await b(q(ticket)),'denied');
    assert.equal(await a(q(null,2)),'denied');assert.equal(await a(direct),'denied');
    assert.equal(await a(q()),100);assert.equal(await redis.exists('character:stat:1'),0);
    console.log('TCP owner_hp=100 no_ticket=denied wrong_character=denied reuse=denied client_write_before_and_after_bind=denied cache_untouched=yes');
    const concurrent=(await issue(token)).ticket,c=await connect();
    const race=await Promise.all([b(q(concurrent)),c(q(concurrent))]);assert.equal(race.filter(x=>x===100).length,1);assert(race.includes('denied'));
    console.log('TCP simultaneous_redemption=2 accepted=1 rejected=1');
    await cmd('invalid');await cmd('damage');assert.equal(await a(q()),73);
    assert.equal(await a(direct),'denied');assert.equal(await a(q()),73);
    console.log('STAT rejected=id,hp,mp,alive,level server_hp=73 after_client_write=73');
    await sql('DELETE FROM character_owner WHERE character_id=1');
    assert.equal(await a(q()),'denied');
    await sql('INSERT INTO character_owner VALUES(1,1)');
    const old=(await issue(token)).ticket;const next=await login();await issue(token,'1',401);
    assert.equal(await a(q()),'denied');const d=await connect();assert.equal(await d(q(old)),'denied');
    const t=(await issue(next)).ticket;assert.equal(await d(q(t)),73);
    await api('logout',{},next);assert.equal(await d(q()),'denied');
    console.log('REVOKE ownership_removed=denied replaced_login=denied outdated_ticket=denied logout=denied');
    const hp=async()=>Number((await sql('SELECT hp FROM character_stat WHERE character_id=1'))[0].hp);
    if(process.env.QA_WAIT_TIMER==='yes'){
        await sql("CREATE TABLE attempted(n INT) ENGINE=MEMORY");
        await sql("CREATE TRIGGER reject_write BEFORE UPDATE ON character_stat FOR EACH ROW BEGIN INSERT INTO attempted VALUES (1); SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT='isolated test'; END");
        const begin=Date.now();await cmd('start');
        const until=async check=>{while(!(await check())){assert(Date.now()-begin<75000,'timer');await sleep(100)}};
        await until(async()=>Number((await sql("SELECT COUNT(*) AS n FROM attempted"))[0]?.n)>0);
        assert.equal(await hp(),100);assert.equal(await redis.sismember('dirty_characters','1'),1);
        console.log('TIMER write_rejected_ms='+ (Date.now()-begin)+' hp=100 pending=1');
        await sql('DROP TRIGGER reject_write');
        await until(async()=>(await hp())===73 && !await redis.sismember('dirty_characters','1'));
        console.log('TIMER retry_observed_ms='+(Date.now()-begin)+' hp=73 pending=0');
    }
    // Six independent logins and TCP sockets. Test-only database.
    for(const query of fs.readFileSync(path.join(__dirname,'../DB/dungeon.sql'),'utf8').split(';'))
        if(query.trim())await sql(query);
    const peers=[], channels=[];
    const message=(id,n)=>{const z=Buffer.alloc(n);z.writeUInt16LE(n);z.writeUInt16LE(id,2);return z};
    const check=async(i,z,expect=0)=>{
        const r=await peers[i](z);
        assert.equal(r.readUInt16LE(2),1014);assert.equal(r.length,36);
        assert.equal(r[4],expect,'user '+i+' packet '+z.readUInt16LE(2)+' got '+r[4]+' expected '+expect);
        return {phase:r[5],players:r.readUInt16LE(6),map:r.readUInt32LE(8),room:r.readBigUInt64LE(12),
            rev:r.readUInt32LE(20),hp:r.readUInt32LE(24),next:r.readUInt32LE(28),tokens:r.readUInt32LE(32)};
    };
    const enter=(i,map=27,code=0,character=i)=>{
        const z=message(1008,16);z.writeBigUInt64LE(BigInt(character),4);z.writeUInt32LE(map,12);
        return check(i,z,code);
    };
    const leave=(i,room,map=27,code=7)=>{
        const z=message(1009,24);z.writeBigUInt64LE(BigInt(i),4);z.writeUInt32LE(map,12);
        z.writeBigUInt64LE(room,16);return check(i,z,code);
    };
    const act=(i,room,rev,code=0)=>{
        const z=message(rev===undefined?1013:1012,16);z.writeBigUInt64LE(room,4);
        z.writeUInt32LE(rev??0,12);return check(i,z,code);
    };
    const count=async()=>{child.stdin.write('rooms\n');return await read()};
    const totals=async()=>[Number((await sql('SELECT COUNT(*) n FROM dungeon_receipt'))[0].n),
        Number((await sql('SELECT COALESCE(SUM(tokens),0) n FROM dungeon_wallet'))[0].n)];
    for(let i=1;i<=6;i++){
        const account=i===1?info:{...info,username:'local_user'+i};
        if(i>1){
            await api('register',account,null,201);
            if(i>2){
                await sql('INSERT INTO `character` VALUES ('+i+')');
                await sql('INSERT INTO character_stat VALUES('+i+',2,100,100,10,8,1,27)');
            }
            await sql('INSERT INTO character_owner VALUES('+i+','+i+')');
        }
        const jwt=(await api('login',account)).token;
        peers[i]=await connect(true);channels[i]=sockets.at(-1);
        await enter(i,27,1);
        const res=await peers[i](q((await issue(jwt,String(i))).ticket,i));
        assert.equal(res.readUInt16LE(2),1003);assert.equal(res.readBigUInt64LE(4),BigInt(i));
    }
    child.stdin.write('attacks\n');
    console.log(await read());
    // Four independent TCP connections submit attack 0 without waiting for each other.
    const team=[1,2,3,4];
    const firstWave=async (room,expected)=>{
        const outcomes=await Promise.all(team.map(async i=>{
            const z=message(1012,16);z.writeBigUInt64LE(room,4);
            const result=await peers[i](z);
            assert.equal(result.readUInt16LE(2),1014);
            return result[4];
        }));
        assert.equal(outcomes.filter(x=>x===0).length,expected);
        assert.equal(outcomes.filter(x=>x===4).length,4-expected);
        const state=await act(1,room);
        assert.equal(state.rev,expected);assert.equal(state.phase,expected===1?1:2);assert.equal(state.hp,10);
        return outcomes.filter(x=>x===0).length;
    };
    let hits=0;
    for(let n=0;n<100;n++){
        const rooms=await Promise.all(team.map(i=>enter(i)));
        const room=rooms[0].room;assert(rooms.every(x=>x.room===room));
        hits+=await firstWave(room,4);
        await Promise.all(team.map(i=>leave(i,room)));
    }
    assert.equal(await count(),'COUNT 0');
    console.log('WAVE tcp=4 rooms=100 first_hits=400 applied='+hits+' stale='+(400-hits));

    await enter(1,27,1,2);
    const other=(await enter(6,1)).room;
    let main=(await enter(1)).room;
    assert.equal((await enter(1)).players,1);
    for(let i=2;i<=4;i++)assert.equal((await enter(i)).room,main);
    const extra=(await enter(5)).room;
    assert.equal(new Set([other,main,extra]).size,3);
    await leave(5,main,27,3);await act(5,main,0,3);
    await leave(5,extra);assert.equal(await count(),'COUNT 2');
    assert.equal((await act(1,main)).players,4);
    assert.equal((await act(6,other)).map,1);
    await enter(5);assert.equal(await count(),'COUNT 3');
    channels[5].end();
    for(let n=0;n<80 && await count()!=='COUNT 2';n++)await sleep(20);
    assert.equal(await count(),'COUNT 2');await leave(6,other,1);
    console.log('ROOM accounts=6 map27=4+1 map1=1 overflow_leave=ok foreign_room=denied disconnect=clean');
    const hpList=[];
    for(let i=1;i<=4;i++){
        const r=await act(i,main,0);
        assert.equal(r.phase,i===1?1:2);assert.equal(r.rev,i);hpList.push(r.hp);
        if(i===1){
            assert.equal((await act(1,main,0,4)).hp,10);
            await leave(4,main);
            const late=(await enter(6)).room;assert.notEqual(late,main);await leave(6,late);
            // #4 left before hitting. Start a fresh four-player run for payout testing.
            for(let k=1;k<=3;k++)await leave(k,main);
            assert.equal(await count(),'COUNT 0');
            const previous=main;
            main=(await enter(1)).room;assert.notEqual(main,previous);
            await act(1,previous,1,3);
            for(let k=2;k<=4;k++)assert.equal((await enter(k)).room,main);
            assert.equal((await act(1,main,0)).hp,10);
        }
    }
    assert.deepEqual(hpList,[10,30,20,10]);
    console.log('FIGHT guard=20->10 boss=30->20->10 stale=blocked late_join=separate old_room=denied');
    await sql("CREATE TRIGGER reject_credit BEFORE INSERT ON dungeon_wallet FOR EACH ROW BEGIN IF NEW.character_id=3 THEN SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT='test'; END IF; END");
    const fail=await act(1,main,1,6);assert.equal(fail.hp,10);assert.equal(fail.rev,4);
    assert.deepEqual(await totals(),[0,0]);
    await sql('DROP TRIGGER reject_credit');
    console.log('ROLLBACK rejected_character=3 receipt_count=0 wallet_sum=0 boss_hp=10 revision=4');
    const win=await act(1,main,1);assert.equal(win.phase,4);assert.equal(win.hp,0);assert.equal(win.rev,5);
    for(let i=1;i<=4;i++)assert.equal((await act(i,main)).tokens,100);
    assert.deepEqual((await sql('SELECT tokens FROM dungeon_wallet ORDER BY character_id')).map(r=>Number(r.tokens)),[100,100,100,100]);
    assert.deepEqual(await totals(),[4,400]);
    assert.equal((await act(1,main,1)).tokens,100); // identical final attack, same sender
    assert.equal((await act(2,main,0)).tokens,100); // old attack, other sender
    assert.deepEqual(await totals(),[4,400]);
    const key=(await sql('SELECT HEX(run_id) k FROM dungeon_receipt WHERE character_id=1'))[0].k;
    child.stdin.write('replay '+key+'\n');assert.equal(await read(),'OK replay');
    assert.deepEqual(await totals(),[4,400]);
    console.log('CLEAR retry_hp=0 receipts=4 wallets=100,100,100,100 same_sender_other_sender_and_sql_replay_sum=400');
    for(let i=1;i<=4;i++)assert.equal((await leave(i,main)).players,4-i);
    assert.equal(await count(),'COUNT 0');
    const fresh=(await enter(1)).room;await enter(2);await enter(3);
    await act(3,fresh,0);await leave(3,fresh);
    for(let n=0;n<4;n++)await act(1,fresh,n);
    assert.equal((await act(2,fresh)).tokens,0);
    assert.deepEqual(await totals(),[5,500]);
    assert.deepEqual((await sql('SELECT tokens FROM dungeon_wallet ORDER BY character_id')).map(r=>Number(r.tokens)),[200,100,100,100]);
    await leave(1,fresh);await leave(2,fresh);assert.equal(await count(),'COUNT 0');
    console.log('EXIT second_run=+100 idle=0 departed=0 final_sum=500 final_rooms=0');
    // Force one database commit to wait while the ONLY IOCP completion worker processes another room.
    const busyRoom=(await enter(1)).room;
    for(const i of [2,3,4])assert.equal((await enter(i)).room,busyRoom);
    const freeRoom=(await enter(6,1)).room;
    await firstWave(busyRoom,4);
    for(const i of team){
        const state=await act(i,busyRoom,0,4);
        assert.equal(state.rev,4);assert.equal(state.next,1);
    }
    await act(1,busyRoom,2,4); // skip over attack 1
    await cmd('hold');
    const finalHit=act(1,busyRoom,1);
    assert.equal(await read(),'HOLDING');
    const rejected=await Promise.all([2,3,4].map(i=>act(i,busyRoom,1,5)));
    assert(rejected.every(r=>r.phase===3 && r.tokens===0));
    assert.equal((await act(6,freeRoom,0)).rev,1);
    await cmd('release');
    const confirmed=await finalHit;
    assert.equal(confirmed.rev,5);assert.equal(confirmed.tokens,100);assert.equal(confirmed.next,2);
    assert.deepEqual(await totals(),[9,900]);
    for(const i of team)await leave(i,busyRoom);
    await leave(6,freeRoom,1);
    console.log('GATE iocp_threads=1 held_commit=1 busy=3 other_room_hit=ok commit_ack_fault=confirmed total=900');
    // A participant leaves between rollback and retry. The paid roster must not shrink.
    const retryRoom=(await enter(1)).room;
    await enter(2);await enter(3);
    await act(1,retryRoom,0);await act(2,retryRoom,0);await act(1,retryRoom,1);await act(2,retryRoom,1);
    await sql("CREATE TRIGGER deny_update BEFORE UPDATE ON dungeon_wallet FOR EACH ROW SIGNAL SQLSTATE '45000' SET MESSAGE_TEXT='retry'");
    const blocked=await act(1,retryRoom,2,6);
    assert.equal(blocked.next,2);assert.equal(blocked.rev,4);
    await leave(2,retryRoom);
    await sql('DROP TRIGGER deny_update');
    assert.equal((await act(1,retryRoom,2)).tokens,100);
    assert.equal((await act(3,retryRoom)).tokens,0);
    assert.deepEqual(await totals(),[11,1100]);
    assert.deepEqual((await sql('SELECT tokens FROM dungeon_wallet ORDER BY character_id')).map(r=>Number(r.tokens)),[400,300,200,200]);
    await leave(1,retryRoom);await leave(3,retryRoom);
    assert.equal(await count(),'COUNT 0');
    console.log('ROSTER left_after_failure=paid idle=0 final_wallets=400,300,200,200 final_rooms=0');

    const uncertain=(await enter(1)).room;
    for(let n=0;n<4;n++)await act(1,uncertain,n);
    await cmd('precommit');
    const denied=await act(1,uncertain,4,6);
    assert.equal(denied.rev,4);assert.equal(denied.tokens,0);
    assert.deepEqual(await totals(),[11,1100]);
    assert.equal((await act(1,uncertain,4)).tokens,100);
    assert.deepEqual(await totals(),[12,1200]);
    await leave(1,uncertain);
    assert.equal(await count(),'COUNT 0');
    console.log('COMMIT injected_before=unpaid retry=100 final_receipts=12 final_sum=1200 final_rooms=0');
    for(const s of sockets)s.end();
    await sleep(100);const exit=once(child,'exit');child.stdin.end('stop\n');assert.equal((await exit)[0],0);
    console.log('PASS owner + TCP + Redis + MySQL');
}
test().catch(e=>{console.error(e.stack);process.exitCode=1}).finally(async()=>{
    for(const s of sockets)s.destroy();
    if(child && child.exitCode===null)child.kill();
    http?.close();redis.disconnect();await pool.end();
});
