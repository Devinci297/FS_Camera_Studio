/* Real aircraft only. See doc/airliner-profiles.md for sources and assumptions.
 * Key, designation, length, span, cockpit-to-main-gear (0 = unknown), source, aliases.
 * Units in metres. Keys are unique library identifiers, not flight plan data. */
(function(root){
  'use strict';
  const data=[
    ["D228","Dornier 228",16.56,16.97,0,"EASA","DO228"],
    ["PC12","Pilatus PC-12",14.4,16.28,0,"Pilatus",""],
    ["DHC3","De Havilland DHC-3 Otter",12.75,17.68,0,"Otter",""],
    ["DHC2","De Havilland DHC-2 Beaver",9.24,14.63,0,"FAA",""],
    ["Y12","Harbin Y-12",14.86,17.24,0,"Harbin",""],
    ["F28","Fokker F28-4000",29.61,25.07,0,"Fokker",""],
    ["SW4","Fairchild Metro III",18.09,17.37,0,"Metro","METROLINER SA227"],
    ["BCS1","Airbus A220-100",34.99,35.08,13.84,"FAA","CS100"],
    ["BCS3","Airbus A220-300",38.71,35.08,15.45,"FAA","CS300 A220"],
    ["A30B","Airbus A300B2/B4",53.49,44.84,22.86,"FAA","A300B2 A300B4"],
    ["A306","Airbus A300-600",54.07,44.84,22.86,"FAA","A300 A300F A306F A300600R"],
    ["A3ST","Airbus Beluga ST",56.15,44.84,0,"AMS","A300600ST"],
    ["A310","Airbus A310-300",46.7,43.89,19.48,"FAA","A310"],
    ["A318","Airbus A318",31.46,34.11,12.92,"FAA",""],
    ["A319","Airbus A319",33.84,34.11,13.69,"FAA","FNX319 FENIXA319 A319CEO"],
    ["A19N","Airbus A319neo",33.84,35.8,13.69,"Airbus",""],
    ["A320","Airbus A320",37.57,34.11,15.3,"FAA","FNX320 FENIXA320 A320CEO A320214"],
    ["A20N","Airbus A320neo",37.57,35.8,15.3,"Airbus","A32NX A320N A320251N A320271N"],
    ["A321","Airbus A321",44.51,34.11,19.57,"FAA","FNX321 FENIXA321 A321CEO"],
    ["A21N","Airbus A321neo",44.51,35.8,19.57,"Airbus","A321N A321LR A321XLR A321NX A321251NX A321271NX"],
    ["A332","Airbus A330-200",58.82,60.3,26.46,"Airbus",""],
    ["A333","Airbus A330-300",63.66,60.3,29.66,"Airbus","A330"],
    ["A337","Airbus Beluga XL",63.09,60.29,29.63,"FAA","A330700"],
    ["A338","Airbus A330-800",58.82,64,25.51,"Airbus","A330800NEO"],
    ["A339","Airbus A330-900",63.66,64,28.68,"Airbus","A339X A330NEO A330900NEO"],
    ["A342","Airbus A340-200",59.44,60.29,27.52,"FAA",""],
    ["A343","Airbus A340-300",63.7,60.29,29.66,"FAA","A340"],
    ["A345","Airbus A340-500",67.94,63.46,31.76,"FAA",""],
    ["A346","Airbus A340-600",75.35,63.46,37.06,"FAA",""],
    ["A359","Airbus A350-900",66.8,64.75,29.78,"Airbus","A350 A350900ULR A350ULR"],
    ["A35K","Airbus A350-1000",73.78,64.75,33.71,"Airbus","A351"],
    ["A388","Airbus A380-800",72.7,79.75,34.29,"Airbus","A380 A380X A388X"],
    ["B703","Boeing 707-300",46.6,44.44,20.85,"FAA","707320"],
    ["B712","Boeing 717-200",37.8,28.44,17.01,"FAA","717"],
    ["B721","Boeing 727-100",40.6,32.92,18.35,"FAA",""],
    ["B722","Boeing 727-200",46.7,33.31,21.4,"FAA","727 B722F"],
    ["B732","Boeing 737-200",30.54,28.35,12.98,"FAA",""],
    ["B733","Boeing 737-300",33.41,31.21,14.05,"FAA",""],
    ["B734","Boeing 737-400",36.45,28.9,15.88,"FAA",""],
    ["B735","Boeing 737-500",31.03,28.9,12.68,"FAA",""],
    ["B736","Boeing 737-600",31.24,35.78,12.83,"FAA",""],
    ["B737","Boeing 737-700",33.6,35.8,14.2,"Boeing",""],
    ["B738","Boeing 737-800",39.5,35.8,17.19,"Boeing","737 B738X 737800X 7378K2 7378AS"],
    ["B739","Boeing 737-900",42.1,35.8,18.78,"Boeing","737900ER"],
    ["B37M","Boeing 737 MAX 7",35.6,35.9,15.03,"Boeing","7377MAX 7377"],
    ["B38M","Boeing 737 MAX 8",39.5,35.9,17.22,"Boeing","737MAX 7378MAX 7378 7378200 737MAX8200"],
    ["B39M","Boeing 737 MAX 9",42.1,35.9,18.93,"Boeing","7379MAX 7379"],
    ["B3XM","Boeing 737 MAX 10",43.8,35.9,0,"Boeing","73710MAX 73710"],
    ["B741","Boeing 747-100",70.65,59.65,28.77,"FAA",""],
    ["B742","Boeing 747-200",70.65,59.65,28.77,"FAA","747200B"],
    ["B743","Boeing 747-300",70.65,59.65,28.77,"FAA",""],
    ["B744","Boeing 747-400",70.66,64.44,28.77,"Boeing","747 747400ER"],
    ["B748","Boeing 747-8",76.26,68.4,33.22,"FAA","7478I"],
    ["BLCF","Boeing 747-400LCF",71.69,64.92,28.96,"FAA","DREAMLIFTER"],
    ["B752","Boeing 757-200",47.34,41.09,21.95,"FAA","757"],
    ["B753","Boeing 757-300",54.44,41.09,26,"FAA",""],
    ["B762","Boeing 767-200",48.52,47.58,21.98,"FAA","767200ER"],
    ["B763","Boeing 767-300",54.96,50.9,25.05,"FAA","767 767300ER"],
    ["B764","Boeing 767-400ER",61.36,51.91,28.04,"FAA","767400"],
    ["B772","Boeing 777-200ER",63.7,60.9,29.5,"Boeing","777200"],
    ["B77L","Boeing 777-200LR",63.7,64.8,28.9,"Boeing",""],
    ["B773","Boeing 777-300",73.9,60.9,34.23,"Boeing",""],
    ["B77W","Boeing 777-300ER",73.9,64.8,34.87,"Boeing","777"],
    ["B778","Boeing 777-8",70.9,71.8,32.06,"Boeing",""],
    ["B779","Boeing 777-9",76.7,71.8,36.18,"Boeing","777X"],
    ["B788","Boeing 787-8",56.7,60.1,25.42,"Boeing",""],
    ["B789","Boeing 787-9",62.8,60.1,28.47,"Boeing","787"],
    ["B78X","Boeing 787-10",68.3,60.1,31.52,"Boeing",""],
    ["E110","Embraer EMB 110",15.1,15.33,5.18,"AMS","BANDEIRANTE"],
    ["E120","Embraer EMB 120",20.03,19.78,6.98,"FAA","BRASILIA"],
    ["E135","Embraer ERJ 135",26.33,20.04,12.44,"ERJ",""],
    ["E140","Embraer ERJ 140",28.45,20.04,0,"ERJ",""],
    ["E145","Embraer ERJ 145",29.87,20.06,14.45,"FAA",""],
    ["E45X","Embraer ERJ 145XR",29.87,19.99,14.45,"FAA",""],
    ["E170","Embraer E170",29.9,26,11.83,"FAA","EMB170"],
    ["E75S","Embraer E175 short wing",31.68,26,11.8,"Embraer","E175S"],
    ["E75L","Embraer E175 long wing",31.68,28.65,11.8,"Embraer","E175 EMB175 E175L"],
    ["E190","Embraer E190",36.24,28.71,14.02,"FAA","EMB190"],
    ["E195","Embraer E195",38.65,28.71,15.91,"FAA","EMB195"],
    ["E290","Embraer E190-E2",36.21,33.71,15.03,"FAA",""],
    ["E295","Embraer E195-E2",41.6,35.12,15.91,"EASA",""],
    ["CRJ1","Bombardier CRJ-100",26.76,21.21,8.75,"FAA",""],
    ["CRJ2","Bombardier CRJ-200",26.76,20.94,11.4,"FAA","CRJ2X"],
    ["CRJ7","Bombardier CRJ-700",32.49,23.26,15.03,"FAA","CRJ550 CRJ5"],
    ["CRJ9","Bombardier CRJ-900",36.21,24.84,17.31,"FAA",""],
    ["CRJX","Bombardier CRJ-1000",39.13,26.18,0,"TC",""],
    ["AT43","ATR 42-300",22.68,24.6,8.78,"FAA","ATR42320"],
    ["AT44","ATR 42-400",22.68,24.6,8.78,"FAA",""],
    ["AT45","ATR 42-500",22.68,24.6,8.78,"FAA",""],
    ["AT46","ATR 42-600",22.67,24.57,8.78,"ATR","ATR42"],
    ["AT72","ATR 72-200",27.16,27.07,10.76,"FAA","ATR72201 ATR72202"],
    ["AT73","ATR 72-210",27.16,27.04,10.76,"FAA","ATR72211 ATR72212"],
    ["AT75","ATR 72-500",27.17,27.05,10.76,"ATR","AT75F"],
    ["AT76","ATR 72-600",27.17,27.05,10.76,"ATR","ATR72 ATR72600F"],
    ["DHC6","De Havilland Twin Otter",15.79,19.81,4.54,"FAA","DHC6300 DHC6400"],
    ["DHC7","De Havilland Dash 7",24.54,28.35,8.53,"FAA","DHC7100"],
    ["DH8A","De Havilland Dash 8-100",22.25,25.91,7.96,"FAA","Q100 DHC8100"],
    ["DH8B","De Havilland Dash 8-200",22.25,25.91,7.96,"FAA","Q200 DHC8200"],
    ["DH8C","De Havilland Dash 8-300",25.69,27.43,10.21,"FAA","Q300 DHC8300"],
    ["DH8D","De Havilland Dash 8-400",32.83,28.42,13.96,"DHC","Q400 DHC8400 DASH8Q400 DH8Q"],
    ["AJ27","COMAC C909",33.46,27.29,0,"COMAC","ARJ21 ARJ21700"],
    ["C919","COMAC C919",38.9,35.8,0,"COMAC",""],
    ["SU95","Sukhoi Superjet 100",29.93,27.8,12.22,"FAA","SSJ100 SSJ95 SJ100 RRJ95"],
    ["MC21","Yakovlev MC-21-300",42.3,35.9,0,"MC","MS21 MC21310"],
    ["YK40","Yakovlev Yak-40",20.36,25,0,"AMS",""],
    ["YK42","Yakovlev Yak-42",36.38,34.88,0,"AMS",""],
    ["F27","Fokker F27",25.25,29,0,"AMS",""],
    ["F50","Fokker 50",25.25,29,0,"AMS",""],
    ["F70","Fokker 70",30.91,28.08,0,"AMS",""],
    ["F100","Fokker 100",35.53,28.08,0,"Fokker",""],
    ["B461","BAe 146-100",26.18,26.33,11.22,"FAA",""],
    ["B462","BAe 146-200",28.56,26.33,11.22,"FAA",""],
    ["B463","BAe 146-300",31,26.34,0,"RJ",""],
    ["ATP","BAe ATP",26.01,30.65,0,"AMS",""],
    ["JS31","BAe Jetstream 31",14.36,15.85,4.54,"FAA",""],
    ["JS32","BAe Jetstream 32",14.36,15.85,6.37,"FAA",""],
    ["JS41","BAe Jetstream 41",19.26,18.41,7.44,"FAA",""],
    ["RJ70","Avro RJ70",26.16,26.34,0,"AMS",""],
    ["RJ85","Avro RJ85",28.56,26.33,11.22,"FAA",""],
    ["RJ1H","Avro RJ100",31,26.33,11.22,"FAA",""],
    ["SF34","Saab 340",19.72,22.74,6.98,"FAA","SF340 SAAB340B"],
    ["SB20","Saab 2000",27.28,24.78,11.34,"FAA",""],
    ["D328","Dornier 328",21.28,20.97,7.62,"FAA","DO328"],
    ["J328","Dornier 328 Jet",21.24,20.97,7.62,"FAA","DO328JET"],
    ["SH33","Shorts 330",17.68,22.77,6.22,"FAA",""],
    ["SH36","Shorts 360",21.58,22.8,7.01,"FAA",""],
    ["B190","Beechcraft 1900",17.59,17.68,7.25,"FAA","B1900 BE1900 1900D 1900C"],
    ["BE99","Beechcraft 99",13.59,13.99,5.43,"FAA",""],
    ["C208","Cessna 208 Caravan",11.46,15.88,2.35,"FAA","CARAVAN"],
    ["C208B","Cessna Grand Caravan EX",12.67,15.88,0,"Cessna","GRANDCARAVAN 208B"],
    ["C408","Cessna SkyCourier",16.8,22.02,0,"Cessna",""],
    ["C402","Cessna 402",11.09,13.47,3.2,"FAA",""],
    ["C404","Cessna 404",12.04,14.11,3.99,"FAA",""],
    ["BN2P","Britten-Norman Islander",10.86,14.94,0,"AMS","BN2 BN2T"],
    ["TRIS","Britten-Norman Trislander",15.01,16.15,0,"AMS",""],
    ["C212","CASA C-212",16.15,20.28,5.52,"AMS",""],
    ["CN35","CASA CN-235",21.35,25.81,7.01,"AMS",""],
    ["L410","Let L-410 UVP-E20",14.42,19.98,0,"Let","L410"],
    ["MA60","Xian MA60",24.71,29.2,0,"MA",""],
    ["AN12","Antonov An-12",34.02,38.04,12.71,"FAA",""],
    ["AN24","Antonov An-24",23.53,29.2,0,"Antonov",""],
    ["AN26","Antonov An-26",23.8,29.2,0,"AMS",""],
    ["AN28","Antonov An-28",12.95,22.06,0,"Antonov",""],
    ["AN72","Antonov An-74",28.07,31.88,8.84,"FAA","AN72"],
    ["A124","Antonov An-124",68.95,73.3,28.04,"FAA",""],
    ["A140","Antonov An-140",22.6,25.5,0,"Antonov",""],
    ["A148","Antonov An-148",29.13,28.91,0,"Antonov",""],
    ["A158","Antonov An-158",31.63,28.91,0,"Antonov",""],
    ["T134","Tupolev Tu-134",37,29,0,"AMS",""],
    ["T154","Tupolev Tu-154",48,37.55,0,"AMS",""],
    ["T204","Tupolev Tu-204",48,42,0,"AMS",""],
    ["T214","Tupolev Tu-214",48,42,0,"AMS",""],
    ["IL18","Ilyushin Il-18",35.9,37.4,0,"AMS",""],
    ["IL62","Ilyushin Il-62",53.12,43.2,0,"AMS",""],
    ["IL76","Ilyushin Il-76",46.6,50.51,20.06,"FAA",""],
    ["IL96","Ilyushin Il-96-300",55.35,60.11,0,"AMS","IL96"],
    ["MD11","McDonnell Douglas MD-11",61.63,51.97,31,"FAA","MD11F"],
    ["MD81","McDonnell Douglas MD-81",45.05,32.89,22.07,"FAA",""],
    ["MD82","McDonnell Douglas MD-82",45.05,32.89,22.07,"FAA","MD80"],
    ["MD83","McDonnell Douglas MD-83",45.05,32.89,22.07,"FAA",""],
    ["MD87","McDonnell Douglas MD-87",39.75,32.89,19.17,"FAA",""],
    ["MD88","McDonnell Douglas MD-88",45.05,32.89,22.07,"FAA",""],
    ["MD90","McDonnell Douglas MD-90",46.51,32.89,23.53,"FAA",""],
    ["DC10","McDonnell Douglas DC-10",55.35,50.38,29.05,"FAA",""],
    ["DC3","Douglas DC-3",19.72,29.02,11.06,"FAA","C47"],
    ["DC3T","Douglas BT-67",20.67,28.96,5.18,"FAA",""],
    ["DC6","Douglas DC-6",30.66,35.81,9.39,"FAA",""],
    ["DC87","Douglas DC-8-70",57.21,45.23,26.06,"FAA",""],
    ["DC91","Douglas DC-9-10",31.82,27.25,14.45,"FAA",""],
    ["DC93","Douglas DC-9-30",36.36,28.44,16.22,"FAA",""],
    ["DC95","Douglas DC-9-50",40.72,28.47,13.32,"FAA",""],
    ["A320F","Airbus A320P2F",37.57,34.11,15.3,"FAA","A320F"],
    ["A321F","Airbus A321P2F",44.51,34.11,19.57,"FAA","A321F"],
    ["A332F","Airbus A330-200F",58.82,60.3,26.46,"Airbus","A332F A330200F"],
    ["A333F","Airbus A330-300P2F",63.66,60.3,29.66,"Airbus","A333F A330300F"],
    ["B733F","Boeing 737-300F",33.41,31.21,14.05,"FAA","B733F"],
    ["B734F","Boeing 737-400F",36.45,28.9,15.88,"FAA","B734F"],
    ["B737F","Boeing 737-700F",33.6,35.8,14.2,"Boeing","B737F"],
    ["B738F","Boeing 737-800BCF",39.5,35.8,17.19,"Boeing","B738F 737800BCF 737800F"],
    ["B744F","Boeing 747-400F",70.66,64.44,28.77,"Boeing","B744F 747400F 747400ERF"],
    ["B748F","Boeing 747-8F",76.26,68.4,33.22,"FAA","B748F 7478F"],
    ["B752F","Boeing 757-200F",47.34,41.09,21.95,"FAA","757200F"],
    ["B763F","Boeing 767-300F",54.9,47.6,25.05,"Boeing","767300F B763F"],
    ["B77LF","Boeing 777F",63.7,64.8,28.9,"Boeing","777F 777200F B77F B77LF"],
    ["B778F","Boeing 777-8F",70.9,71.8,32.06,"Boeing","7778F"],
    ["A35F","Airbus A350F",70.8,64.75,0,"Airbus",""],
    ["E275","Embraer E175-E2",32.3,31,0,"Embraer",""],
    ["I114","Ilyushin Il-114-300",26.9,29.87,0,"IL","IL114"],
  ];
  // Lateral design eye offset and cabin width. Only use dimensions available
  // for the family. Missing data omits the corresponding seat/window views.
  const decks=[
    [/^BCS[13]$/, .50, 3.28],
    [/^E(170|75S|75L|275|190|195|290|295)$/, .53, 2.74],
    [/^A30[B6]$/, .53, 0],
    [/^A(318|319|320|321|19N|20N|21N)$/, .53, 3.63],
    [/^A33[2389]$/, .53, 5.26],
    [/^A34/, .53, 5.29],
    [/^A35/, .53, 5.61],
    [/^A388$/, .53, 6.5],
    [/^B(73[2-9]|3[789X]M)$/, .51, 3.54],
    [/^B74[48]$/, .53, 6.13],
    [/^B75/, .53, 3.54],
    [/^B76/, .53, 4.72],
    [/^B77[23LW]$/, .53, 5.82],
    [/^B78/, .53, 5.47],
    [/^B77[89]$/, .53, 0],
  ];
  const compact=s=>s.toUpperCase().replace(/[^A-Z0-9]/g,'');
  const entries=data.map(([id,name,length,span,gear,source,extra])=>{
    const cargo=id.endsWith('F');
    const family=cargo&&id.length===5?id.slice(0,-1):id;
    const [,eye=0,cabin=0]=decks.find(([re])=>re.test(family))||[];
    const width=cargo?0:cabin;
    const short=compact(name.split(' ').slice(1).join(' '));
    const aliases=new Set([id,compact(name),...extra.split(' ').filter(Boolean)]);
    if(short.length>=4 && /[0-9]/.test(short))aliases.add(short);
    if(name.startsWith('Boeing '))aliases.add('B'+short);
    if(name.startsWith('ATR '))aliases.add('ATR'+short);
    return {id,name,length,span,gear,source,eye,width,aliases:[...aliases]};
  }).sort((a,b)=>a.name.localeCompare(b.name));
  const byId=new Map(entries.map(e=>[e.id,e]));
  const aliases=new Map();
  for(const e of entries)for(const a of e.aliases)aliases.set(a,e);

  function rank(key){
    const broad=/^(A220|A330|A340|A350|B737|737MAX|737|747|777|ATR42|ATR72|E175|MD80|787|757|767|727)$/.test(key);
    return broad?1:key.length;
  }

  function detect({variantKey,modelKey,title}){
    // The variant often contains the stretch, even when the parent directory
    // only identifies the family. Prefer specific names to family aliases.
    let best=0,match=null;
    for(const field of [variantKey,modelKey,title]){
      const tokens=String(field||'').toUpperCase().replace(/(?:TOLISS|INIBUILDS|PMDG|FLIGHTFACTOR|FLYBYWIRE|ASOBO)(?=[AB0-9])/g,' ')
        .split(/[^A-Z0-9]+/).filter(Boolean);
      for(let i=0;i<tokens.length;i++){
        let word='';
        for(let j=i;j<Math.min(tokens.length,i+5);j++){
          word+=tokens[j];
          const key=word.replace(/^BOEING|^AIRBUS/,'').replace(/^B(?=7\d{2}\d)/,'');
          const e=aliases.get(key)||aliases.get(word);
          if(!e)continue;
          const score=rank(key);
          if(score>best){best=score;match=e;}
        }
      }
    }
    return match;
  }

  function model(e,aircraft){
    const ini=e.id==='A388'&&aircraft?.modelKey==='inibuilds-a380'&&
      aircraft.variantKey==='presets/inibuilds/a380-800_rr_basic/config';
    return {airliner:e,fit:ini?fitIni380:null,source:e.source+' · Real aircraft dimensions'+(ini?' · iniBuilds RR Basic calibration':''),length:e.length,span:e.span,
      lengthKnown:true,spanKnown:true,radius:0,center:[0,0,0],eye:-e.eye,cockpit:[],polygons:[]};
  }

  // Package-specific registration, in metres. SimObject axes are left, up,
  // forward. The SDK eyepoint is below the cabin on this particular variant.
  // Keep the real-world portable library and other variants independent.
  function fitIni380(views){
    const eye=[.525189,1.327595,13.326084];
    const interior=(group,name,x,y,z,heading,pitch,fov)=>({
      group,name,position:[z-eye[2],eye[0]-x,eye[1]-y].map(v=>+v.toFixed(6)),
      heading,pitch,fov,exterior:false,favorite:true
    });
    const fitted=new Map();
    const set=(original,...args)=>fitted.set(original,interior(...args));
    const extra=[];
    const add=(...args)=>extra.push(interior(...args));
    set('Pilot','Cockpit','Pilot',.504,7.168,21.797,0,-12,68);
    set('Approach','Cockpit','Approach',.504,7.20,21.98,0,-5,48);
    set('Wide cockpit','Cockpit','Wide cockpit',.47,7.168,21.71,14,-14,94);
    set('Left window','Cockpit','Left window',.504,7.168,21.797,-82,-5,70);
    set('Right window','Cockpit','Right window',-.504,7.168,21.797,82,-5,70);
    set('Flight instruments','Instruments','Captain PFD & ND',.49,7.11,21.89,0,-33.5,40);
    set('Center panel','Instruments','ECAM overview',0,7.13,21.84,0,-39,43);
    set('Lower console','Pedestal','Pedestal overview',0,7.14,21.58,0,-71,53);
    set('Upper panel','Overhead','Overhead overview',0,7.00,21.53,0,65,63);
    set('First officer','Cockpit','First officer',-.515,7.168,21.797,0,-12,68);
    set('Center flight deck','Cockpit','Center flight deck',0,7.168,21.797,0,-19,84);
    set('Jumpseat','Cockpit','Jumpseat',0,7.288,20.847,0,-11,84);
    add('Instruments','FO PFD & ND',-.49,7.11,21.89,0,-33.5,40);
    add('Instruments','Autopilot FCU',0,7.148,21.76,0,-16,33);
    add('Instruments','Engine display',0,7.015,21.94,0,-29,25);
    add('Instruments','System display',0,6.984,22.015,0,-53,27);
    add('Overhead','Forward overhead',0,7.06,21.86,0,62,53);
    add('Overhead','Aft overhead',0,7.14,21.046,0,67,56);
    add('Pedestal','Thrust levers',0,7.073,21.832,0,-67,39);
    add('Pedestal','Aft pedestal',0,7.06,21.406,0,-78,49);
    for(const side of [1,-1]){
      const seat=side>0?'Captain':'FO',label=side>0?'Left':'Right';
      add('Instruments',seat+' EFB',side*.658,7.002,21.947,-side*30,-39,39);
      add('FMS',seat+' FMC / MFD',side*.189,6.984,22.015,0,-53,28);
      add('FMS',seat+' keyboard',side*.182,6.943,22.027,0,-71,32);
      add('Pedestal',seat+' radio',side*.18,6.89,21.932,0,-82,30);
      add('Overhead',label+' overhead',side*.202,7.093,21.454,0,68,46);
      // Aim through both panes. Offset the eye longitudinally to compensate
      // for the oblique view across the depth of the window reveal.
      function windowView(upper,name,station,bearing,pitch,original){
        const z=station-(upper ? .235 : .29)/Math.tan(bearing*Math.PI/180);
        const args=[upper?'Upper deck':'Main deck',label+' '+name,side*(upper?2.67:3.16),
          upper?8.95:6.185,z,-side*bearing,pitch,66];
        if(original)set(label+' '+original,...args);else add(...args);
      }
      windowView(false,'ahead of wing',.986,111,-8,'ahead of wing');
      windowView(false,'aft of wing',-23.411,63,-7,'aft of wing');
      windowView(false,'engine',4.199,106,-13);
      windowView(false,'over wing',-5.618,90,-8);
      windowView(false,'flaps',-14.521,78,-9);
      windowView(true,'forward',.326,106,-13);
      windowView(true,'over wing',-4.958,94,-13);
      windowView(true,'flaps',-11.346,84,-14);
      windowView(true,'aft',-19.601,72,-12);
    }
    // Preserve the existing numbered view bindings. The simulator origin
    // is forward of the fuselage midpoint and below its vertical center.
    return views.map(v=>{
      if(!v.exterior)return fitted.get(v.name)||v;
      const [f,r,d]=v.position;
      return {...v,favorite:true,name:v.name==='Overhead'?'Top down':v.name,position:[f-11,r,d-6.2]};
    }).concat(extra);
  }

  function extras(m,add){
    const {span,length,airliner:e}=m;
    if(e.eye){
      add('Flight deck','First officer',[0,2*e.eye,0],0,-4,68,true);
      add('Flight deck','Center flight deck',[0,e.eye,0],0,-14,84);
      add('Flight deck','Jumpseat',[-.95,e.eye,-.12],0,-11,84);
    }
    if(e.width&&e.gear){
      // Relative to captain's design eye. The main gear station is a proxy
      // for the trailing portion of the wing. Not an exact cabin seating plan.
      const lateral=e.width/2-.18,down=e.id==='A388'?1.55:e.id.startsWith('B74')?3.3:.18;
      for(const side of [-1,1]){
        const label=side<0?'Left':'Right',right=e.eye+side*lateral;
        for(const aft of [false,true]){
          const station=e.gear+(aft ? .15 : -.18)*length;
          const forward=station-e.gear+.035*length,out=side*(span*.28-lateral);
          const heading=Math.atan2(out,forward)*180/Math.PI;
          const pitch=-Math.atan2(e.width*.32,Math.hypot(forward,out))*180/Math.PI;
          add('Cabin windows',label+(aft?' aft of wing':' ahead of wing'),[-station,right,down],heading,pitch,66);
        }
      }
    }
    // Exterior origin is approximated by the airframe midpoint. Estimate
    // the nose-to-eye distance only to transfer the gear station to this frame.
    const noseToEye=Math.min(3.6,length*.065);
    const gearX=e.gear?length/2-noseToEye-e.gear:0;
    for(const side of [-1,1]){
      const x=gearX-length*.13,y=side*span*.59,z=-span*.055;
      add('Wing cameras',side<0?'Left wingtip':'Right wingtip',[x,y,z],
        Math.atan2(-y,-x)*180/Math.PI,Math.atan2(z,Math.hypot(x,y))*180/Math.PI,70);
    }
  }
  const api={entries,byId,detect,rank,model,extras};
  root.FSCAirliners=api;
  if(typeof module!=='undefined')module.exports=api;
})(typeof globalThis!=='undefined'?globalThis:window);
