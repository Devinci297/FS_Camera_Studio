/* Deterministic aircraft camera planning. Positions are meters forward/right/down.
 * The simulator supplies the eye anchor. Never mix its datum with the exterior origin. */
(function(root){
  'use strict';
  const A=typeof module!=='undefined'?require('./aircraft-study.js'):root.FSCAircraftStudy;
  const F=typeof module!=='undefined'?require('./airliners.js'):root.FSCAirliners;
  const M=typeof module!=='undefined'?require('./math.js'):root.FSCMath;
  const validSize=n=>Number.isFinite(n)&&n>=.5&&n<=400;
  const validPoint=p=>Array.isArray(p)&&p.length===3&&p.every(v=>Number.isFinite(v)&&Math.abs(v)<=400);

  function measure(aircraft,catalog={}){
    const g=aircraft.geometry||{},acf=g.acfProperties;
    const key=aircraft.modelKey.toLowerCase()+'|'+(aircraft.variantKey||'').toLowerCase();
    let study=catalog[key],eye=g.eyeRightMeters;
    if(acf){
      eye=(acf['acf/_pe_xyz/0']-(acf['acf/_cgX']||0))*.3048;
      try{study=A.fromAcf(acf,{cameraOnly:true});}catch(_){study=null;}
    }
    const radius=validSize(g.radiusMeters)?g.radiusMeters:0;
    const measuredSpan=validSize(study&&study.spanMeters)?study.spanMeters:g.spanMeters;
    const span=validSize(measuredSpan)?measuredSpan:Math.min(400,radius*2)||12;
    const lengthKnown=validSize(study&&study.lengthMeters);
    const length=lengthKnown?study.lengthMeters:Math.min(400,Math.max(.5,radius*1.8||span*.9));
    const center=[0,0,0];
    if(study){
      if(validPoint(study.center))center.splice(0,3,...study.center);
      else if(study.landmarks){
        const nose=study.landmarks.find(l=>l.name==='Nose'),tail=study.landmarks.find(l=>/^Tail/.test(l.name));
        if(nose&&tail&&validPoint(nose.point)&&validPoint(tail.point))
          for(let i=0;i<3;i++)center[i]=(nose.point[i]+tail.point[i])/2;
      }
    }
    return {span,length,radius,center,eye:Number.isFinite(eye)&&Math.abs(eye)<=1.5?eye:0,
      source:study?study.source:radius||validSize(measuredSpan)?'Simulator measurements':'Pilot eyepoint only',
      spanKnown:validSize(measuredSpan),lengthKnown,
      cockpit:study&&study.cockpit||[],polygons:study&&study.polygons||[]};
  }

  function plan(model){
    const {span,length,center,eye}=model;
    if(!validSize(span)||!validSize(length))throw Error('Use a span and length between 0.5 and 400 m.');
    const views=[];
    const add=(group,name,position,heading,pitch,fov,favorite=false)=>{
      views.push({group,name,position,heading,pitch,fov,favorite,exterior:group==='Exterior'||group==='Wing cameras'});
    };
    // Keep the head inside the aircraft even for a tandem or single-seat cockpit.
    // Aim toward the center stack using the measured lateral distance to centerline.
    const origin=validPoint(model.seat)?model.seat:[0,0,0];
    const panelDistance=Math.max(.35,Math.min(.98,Math.max(.62,length*.027))-origin[0]);
    const inward=Math.atan2(-eye-origin[1],panelDistance)*180/Math.PI;
    add('Cockpit','Pilot',origin,0,0,68,true);
    add('Cockpit','Approach',origin,0,-6,48,true);
    add('Cockpit','Wide cockpit',origin,inward*.32,-12,94);
    add('Cockpit','Left window',origin,-82,-5,70,true);
    add('Cockpit','Right window',origin,82,-5,70,true);
    add('Instruments','Flight instruments',origin,0,-24,40,true);
    add('Instruments','Center panel',origin,inward,-28,43);
    add('Instruments','Lower console',origin,inward,-56,48);
    add('Instruments','Upper panel',origin,inward,48,56);
    for(const view of model.cockpit){
      if(!validPoint(view.position)||![view.heading,view.pitch].every(Number.isFinite))continue;
      add('Aircraft presets',view.name,view.position,view.heading,Math.max(-89,Math.min(89,view.pitch)),view.instrument?42:68);
    }
    // Fit the projected frame with margin. Preserve room for a long nose/tail,
    // and for parts beyond the measured wing (e.g. a rotor or floats).
    const fov=56,half=Math.tan(fov*Math.PI/360);
    function outside(name,bearing,elevation,favorite){
      const a=bearing*Math.PI/180,b=elevation*Math.PI/180;
      const width=Math.abs(Math.cos(a))*span+Math.abs(Math.sin(a))*length;
      const depth=Math.abs(Math.sin(a))*span+Math.abs(Math.cos(a))*length;
      const range=Math.max(model.radius*1.25,depth*.5+Math.max(width,depth*Math.sin(b)*1.45)*.61/half,3);
      const pos=[center[0]+range*Math.cos(a)*Math.cos(b),center[1]+range*Math.sin(a)*Math.cos(b),center[2]-range*Math.sin(b)];
      add('Exterior',name,pos,bearing>0?bearing-180:bearing+180,-elevation,fov,favorite);
    }
    outside('Chase',180,10,true);
    outside('Front quarter',-35,12,true);
    outside('Nose',0,4,false);
    outside('Left profile',-90,5,true);
    outside('Right profile',90,5,false);
    outside('Rear quarter',145,16,false);
    outside('Overhead',180,87,false);
    if(model.airliner)F.extras(model,add);
    return model.fit?model.fit(views):views;
  }
  function viewIcon(name, isCategory) {
    const text = (name || '').toLowerCase();
    // Category-only words. Camera names skip these because their automatic icon also decides Glance view.
    if (isCategory) {
      if (/taxi.*\bsigns?\b/.test(text)) return 'view-taxi-sign';
      if (/overhead/.test(text)) return 'view-overhead';
      if (/pedestal|thrust|quadrant/.test(text)) return 'view-pedestal';
      if (/\bfm[cs]\b|\bm?cdu\b/.test(text)) return 'view-fms';
      if (/\bnav(igation)?\b/.test(text)) return 'view-navigation';
      if (/\bengineer\b/.test(text)) return 'view-engineer';
      if (/main deck|lower deck/.test(text)) return 'view-main-deck';
      if (/upper deck/.test(text)) return 'view-upper-deck';
      if (/window/.test(text)) return 'view-window';
      if (/\bpresets?\b/.test(text)) return 'view-presets';
      if (/\bmotion\b/.test(text)) return 'view-motion';
    }
    if (/runway|threshold|approach/.test(text)) return 'view-runway';
    if (/gate|jetway/.test(text)) return 'view-gate';
    if (/apron|parking|ramp/.test(text)) return 'view-apron';
    if (/taxi/.test(text)) return 'view-taxiway';
    if (/tower/.test(text)) return 'view-tower';
    if (/airport/.test(text)) return 'map-pin';
    if (/pfd|mfd|instrument|g1000|radio|avionics|autopilot/.test(text)) return 'view-instrument';
    if (/throttle|mixture|trim|control|pedal/.test(text)) return 'view-controls';
    if (/cabin|seat|copilot|passenger/.test(text)) return 'view-seat';
    if (/wing/.test(text)) return 'view-wing';
    if (/tail|rear/.test(text)) return 'view-tail';
    if (/front|nose/.test(text)) return 'view-front';
    if (/walk.?around/.test(text)) return 'view-walkaround';
    if (/fly.?by|flypast|fly.?past/.test(text)) return 'view-flyby';
    if (/orbit/.test(text)) return 'view-orbit';
    if (/cinematic|movie|film/.test(text)) return 'view-cinematic';
    if (/spotting|spotter|binocular/.test(text)) return 'view-spotting';
    if (/window/.test(text)) return 'view-window';
    if (/gear|wheel/.test(text)) return 'view-wheel';
    if (/drone/.test(text)) return 'view-drone';
    if (/pilot|cockpit|flight deck|landing/.test(text)) return 'view-cockpit';
    if (/exterior|external/.test(text)) return 'plane';
    if (isCategory && /\bengines?\b/.test(text)) return 'view-engine';
    if (isCategory && /favou?rite/.test(text)) return 'star';
    return isCategory ? 'folder-open' : 'camera';
  }
  function newCamera(categoryId, name, template) {
    const base = template ? JSON.parse(JSON.stringify(template)) : {
      mode: 'aircraftCockpit', requiredCapabilities: ['cockpitPose', 'interaction', 'fov'],
      positionMetersFRD: [0, 0, 0], orientationCameraToAnchorXYZW: [0, 0, 0, 1],
      projection: { kind: 'simulatorFovRadians', value: 1.0821, axis: 'adapterDefined' },
      transition: { kind: 'smoothstep3', durationSeconds: 0.65, delaySeconds: 0 },
      interaction: true, trackingPolicy: 'nativeIfQualified', effects: { enabled: false },
      temporaryLookPolicy: 'resetOnRecall', followHorizon: 1, seedDefinitionName: null,
    };
    delete base.glance; // the module derives it from the new camera's icon or name
    delete base.cinematic; // and Cinematic mode inclusion from its view type
    return Object.assign(base, { id: M.uuid(), categoryId, name, viewId: 0, favorite: true });
  }

  // Both the offline export and the editor use this profile encoder.
  function encode(selected,append=false){
    const groups=[],list=[];
    for(const v of selected){
      let group=groups.find(g=>g.name===v.group);
      if(!group){
        group={id:M.uuid(),name:v.group,icon:viewIcon(v.group,true),cameraIds:[]};
        groups.push(group);
      }
      const cam=newCamera(group.id,v.name);
      if(v.exterior){
        cam.mode='aircraftExterior';cam.interaction=false;cam.trackingPolicy='off';cam.requiredCapabilities=[];
      }
      cam.favorite=v.favorite;cam.glance=['Instruments','Overhead','Pedestal','FMS'].includes(v.group);
      cam.icon=cam.glance?'view-instrument':viewIcon(v.name,false);
      cam.positionMetersFRD=v.position.slice();
      cam.orientationCameraToAnchorXYZW=M.quatFromHpb(v.heading,v.pitch,0);
      cam.projection.value=M.degToRad(v.fov);
      if(!append)cam.viewId=list.length+1;
      group.cameraIds.push(cam.id);
      if(!group.defaultCameraId)group.defaultCameraId=cam.id;
      list.push(cam);
    }
    return {categories:groups,cameras:list,defaultCameraId:list[0].id};
  }
  root.FSCCameraPlan={measure,plan,encode,newCamera,viewIcon};
  if(typeof module!=='undefined')module.exports=root.FSCCameraPlan;
})(typeof globalThis!=='undefined'?globalThis:window);
