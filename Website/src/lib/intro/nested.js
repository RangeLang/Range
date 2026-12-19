// A single 3D scene. Every camera position renders the same nested objects.
const clamp=(x,a=0,b=1)=>Math.min(b,Math.max(a,x))
const lerp=(a,b,k)=>a+(b-a)*k
const smooth=x=>(x=clamp(x),x*x*(3-2*x))
function random(key){return ()=>((key=(Math.imul(1664525,key)+1013904223)>>>0)/4294967296)}
function scatter(seed){
  const r=random(seed)
  function field(owner,level){
    const list=[],count=[11,5,3][level]
    for(let i=0;i<count;i++){
      let size=[.224,.305,.382][level]*(1-.37*i/count)*(.97+.1*r())
      for(let attempt=0;;attempt++){
        if(attempt>0&&attempt%38===0)size*=.89
        const x=(r()-.5)*(.96-size),y=(r()-.5)*(.96-size)
        if(list.some(p=>Math.hypot(x-p.x,y-p.y)<(p.size+size)*.711))continue
        list.push({x,y,size});break
      }
    }
    list.sort((a,b)=>a.x-b.x+.35*(a.y-b.y))
    owner.children=list.map((p,i)=>{
      const note=level===0?i%3:(owner.note+i)%3
      return {x:owner.x+p.x*owner.size,y:owner.y+p.y*owner.size,z:owner.z+(level===0?0:owner.size*.19),size:p.size*owner.size,note,level,id:i}
    })
    if(level<2)for(const child of owner.children)field(child,level+1)
  }
  const scene={x:0,y:0,z:0,size:1,level:-1}
  field(scene,0)
  return scene
}

// The projected polygons are batched into a single WebGL draw. A browser
// with WebGL disabled can paint the same geometry with the 2D context.
function paint(canvas){
  const gl=canvas.getContext('webgl',{alpha:true,antialias:true,premultipliedAlpha:true})
  if(!gl){
    const c=canvas.getContext('2d')
    return {begin(w,h){c.setTransform(canvas.width/w,0,0,canvas.height/h,0,0);c.clearRect(0,0,w,h)},
      poly(points,col,a){c.globalAlpha=a;c.fillStyle='rgb('+col.join(',')+')';c.beginPath();for(const p of points)c.lineTo(...p);c.fill()},end(){}}
  }
  const program=gl.createProgram()
  function shader(type,src){
    const s=gl.createShader(type);gl.shaderSource(s,src);gl.compileShader(s)
    if(!gl.getShaderParameter(s,gl.COMPILE_STATUS))throw Error(gl.getShaderInfoLog(s))
    gl.attachShader(program,s)
  }
  shader(gl.VERTEX_SHADER,'attribute vec2 p;attribute vec4 c;varying vec4 col;uniform vec2 scale;void main(){gl_Position=vec4(p*scale+vec2(-1.,1.),0.,1.);col=c;}')
  shader(gl.FRAGMENT_SHADER,'precision mediump float;varying vec4 col;void main(){gl_FragColor=col;}')
  gl.linkProgram(program);gl.useProgram(program)
  const scale=gl.getUniformLocation(program,'scale')
  gl.bindBuffer(gl.ARRAY_BUFFER,gl.createBuffer())
  for(const [name,n,offset] of [['p',2,0],['c',4,8]]){
    const loc=gl.getAttribLocation(program,name)
    gl.enableVertexAttribArray(loc);gl.vertexAttribPointer(loc,n,gl.FLOAT,false,24,offset)
  }
  gl.enable(gl.BLEND);gl.blendFuncSeparate(gl.SRC_ALPHA,gl.ONE_MINUS_SRC_ALPHA,gl.ONE,gl.ONE_MINUS_SRC_ALPHA)
  const data=new Float32Array(760000)
  let i=0
  function vertex(p,col,a){
    data[i++]=p[0];data[i++]=p[1]
    data[i++]=col[0]/255;data[i++]=col[1]/255;data[i++]=col[2]/255;data[i++]=a
  }
  return {
    begin(w,h){i=0;gl.viewport(0,0,canvas.width,canvas.height);gl.clear(gl.COLOR_BUFFER_BIT);gl.uniform2f(scale,2/w,-2/h)},
    poly(points,col,a){
      for(let j=2;j<points.length;j++){vertex(points[0],col,a);vertex(points[j-1],col,a);vertex(points[j],col,a)}
    },
    end(){gl.bufferData(gl.ARRAY_BUFFER,data.subarray(0,i),gl.DYNAMIC_DRAW);gl.drawArrays(gl.TRIANGLES,0,i/6)}
  }
}
const dark=[68,76,90],white=[255,255,255],amber=[255,125,30]
const materials=[
  [[34,98,172],[115,178,245],[69,128,200],[167,216,255]],
  [[17,81,205],[96,172,255],[31,114,239],[187,223,255]],
  [[0,32,148],[28,106,231],[39,70,204],[91,197,255]]
]
function contains(x,y,points){
  let hit=false
  for(let i=0,j=points.length-1;i<points.length;j=i++){
    const [a,b]=points[i],[u,v]=points[j]
    if((b>y)!==(v>y)&&x<(u-a)*(y-b)/(v-b)+a)hit=!hit
  }
  return hit
}
export function world(canvas,indicator){
  let brush=paint(canvas),W,H,ratio,needs=true
  let seed=513,scene=scatter(seed),focus=scene,path=[scene],hit=[],hover,now=0,lastNotes
  const camera={x:0,y:0,z:0,az:.59,tilt:.58,zoom:1},target={...camera}
  function resize(){
    W=canvas.clientWidth;H=canvas.clientHeight;ratio=Math.min(2,devicePixelRatio)
    canvas.width=Math.round(W*ratio);canvas.height=Math.round(H*ratio);needs=true
  }
  const observer=new ResizeObserver(resize);observer.observe(canvas);resize()
  canvas.onwebglcontextlost=e=>e.preventDefault()
  canvas.onwebglcontextrestored=()=>{brush=paint(canvas);needs=true}
  function line(p,q,col,alpha,width=1){
    const x=q[0]-p[0],y=q[1]-p[1],s=width/(2*Math.hypot(x,y)||1),u=-y*s,v=x*s
    brush.poly([[p[0]-u,p[1]-v],[p[0]+u,p[1]+v],[q[0]+u,q[1]+v],[q[0]-u,q[1]-v]],col,alpha)
  }
  function rim(p,c,a,w){for(let i=0;i<4;i++)line(p[i],p[(i+1)%4],c,a,w)}
  let X,Y,S,C,k,ox,oy
  const project=(x,y,z)=>[ox+k*((x-camera.x)*X-(y-camera.y)*Y),oy+k*((x-camera.x)*Y*S+(y-camera.y)*X*S-(z-camera.z)*C)]
  function square(x,y,z,size){
    const r=size/2
    return [project(x-r,y-r,z),project(x+r,y-r,z),project(x+r,y+r,z),project(x-r,y+r,z)]
  }
  function drawField(owner,beat,notes){
    const sorted=[...owner.children].sort((a,b)=>(a.x-b.x)*Y+(a.y-b.y)*X)
    for(const p of sorted){
      const {x,y,z,size,level,note}=p
      const age=(beat+4-note)%4,energy=age<.12?smooth(age/.12):1-smooth((age-.12)/1.04)
      const growth=.5+.32*clamp((notes[note]-34)/56)+.17*energy
      const h=size*growth,px=size*k
      const [u,v]=project(x,y,z)
      if(u< -px||u>W+px||v< -px||v>H+2*px)continue
      const [edge,face,side,cap]=materials[level]
      const top=square(x,y,z+h,size),bottom=square(x,y,z,size)
      const hot=p===hover, thin=level===0
      const near=[],far=[]
      for(let i=0;i<4;i++){
        const j=(i+1)%4,wall=[bottom[i],bottom[j],top[j],top[i]]
        ;(bottom[i][0]>bottom[j][0]?near:far).push(wall)
      }
      near.sort((a,b)=>a[1][0]-b[1][0])
      if(owner===focus)hit.push([p,top,...near])
      if(level<2){
        for(let i=1;i<=5;i++)brush.poly(square(x+size*i*.012,y+size*i*.006,z,size*(1+i*.035)),dark,.018)
        brush.poly(bottom,side,thin?.17:.24)
        rim(bottom,edge,.44,.85)
        for(const wall of far){brush.poly(wall,face,.11);rim(wall,edge,.25,.7)}
        drawField(p,beat,notes)
      }
      const strength=[.13,.41,.97][level]+(hot?.095:0)
      for(let i=0;i<near.length;i++){
        const wall=near[i]
        brush.poly(wall,i===0?face:side,strength)
        if(px>7)rim(wall,edge,thin?.61:.66,thin?1:.68)
      }
      brush.poly(top,cap,level===2?1:strength+.025)
      if(px>6)rim(top,edge,hot?.99:.76,hot?1.8:thin?1.15:.7)
      if(px>15)line(top[0],top[1],white,.85,1)
      if(hot)rim(square(x,y,z+h,size*1.043),edge,.7,1.25)
      if(energy>0&&level===0){
        const z2=z+size*(.01+.15*(1-energy))
        rim(square(x,y,z2,size),edge,energy*.72,1.3)
        brush.poly(top,white,energy*.19)
      }
    }
  }
  function frame(ms,notes,dt){
    let moving=false
    for(const key of Object.keys(target)){
      const d=target[key]-camera[key]
      if(Math.abs(d)<1e-6){camera[key]=target[key];continue}
      moving=true
    }
    if(!moving&&!needs&&now===ms&&notes===lastNotes)return
    needs=false;now=ms;lastNotes=notes
    // Interpolate reciprocal scale with the center to keep the point of interest on screen.
    const step=1-Math.exp(-dt/109)
    const nextZoom=camera.zoom*(target.zoom/camera.zoom)**step
    const weight=camera.zoom===target.zoom?step:(1-camera.zoom/nextZoom)/(1-camera.zoom/target.zoom)
    for(const key of ['x','y','z'])camera[key]=lerp(camera[key],target[key],weight)
    for(const key of ['az','tilt'])camera[key]=lerp(camera[key],target[key],step)
    camera.zoom=nextZoom
    brush.begin(W,H);hit=[]
    X=Math.cos(camera.az);Y=Math.sin(camera.az);S=Math.sin(camera.tilt);C=Math.cos(camera.tilt)
    const diagonal=Math.abs(X)+Math.abs(Y)
    k=Math.min((W-16)/diagonal,(H-20)/(diagonal*S+.18*C))*camera.zoom
    ox=W*.5;oy=H*.54
    const plane=square(0,0,0,1)
    brush.poly(plane,[225,231,232],.35)
    rim(plane,dark,.3,.9)
    for(let i=0;i<4;i++){
      const [x,y]=plane[i];line([x-4,y],[x+4,y],dark,.7);line([x,y-4],[x,y+4],dark,.7)
    }
    for(let i=1;i<32;i++)for(let j=1;j<32;j++){
      const [x,y]=project(i/32-.5,j/32-.5,0)
      if(x<0||y<0||x>W||y>H)continue
      const r=(i%4===0&&j%4===0)?.88:.5
      brush.poly([[x-r,y-r],[x+r,y-r],[x+r,y+r],[x-r,y+r]],dark,.34)
    }
    drawField(scene,ms/450,notes)
    brush.end()
    indicator(camera.zoom,focus.level+1)
  }
  function setFocus(obj){
    focus=obj;path.length=obj.level+2;path[obj.level+1]=obj
    target.x=obj.x;target.y=obj.y;target.z=obj.z+(obj.level<0?0:.19*obj.size)
    target.zoom=1/obj.size;target.tilt=.58+.2*(obj.level+1)
    hover=null;needs=true
  }
  function level(n){
    if(n<path.length){setFocus(path[n]);return}
    while(focus.level+1<n){
      const dist=p=>Math.hypot(p.x-focus.x,p.y-focus.y)
      setFocus(focus.children.reduce((a,b)=>dist(a)<dist(b)?a:b))
    }
  }
  function pick(x,y){
    for(let i=hit.length-1;i>=0;i--){
      const [p,...faces]=hit[i]
      if(faces.some(f=>contains(x,y,f)))return p
    }
  }
  function zoom(factor,x=W/2,y=H/2){
    const base=k/camera.zoom, n=clamp(target.zoom*factor,1,80)
    const amount=(1/target.zoom-1/n)/base
    const u=(x-ox)*amount,v=(y-oy)*amount/S
    target.x=clamp(target.x+u*X+v*Y,-.5,.5)
    target.y=clamp(target.y-u*Y+v*X,-.5,.5)
    target.zoom=n
    if(n===1)setFocus(scene)
  }
  let pointers=new Map(),dragged=false
  canvas.onpointerdown=e=>{
    canvas.setPointerCapture(e.pointerId)
    pointers.set(e.pointerId,[e.offsetX,e.offsetY])
    dragged=pointers.size>1
  }
  canvas.onpointermove=e=>{
    const x=e.offsetX,y=e.offsetY,was=pointers.get(e.pointerId)
    if(!was){
      hover=pick(x,y);needs=true;canvas.style.cursor=hover&&hover.children?'zoom-in':'grab';return
    }
    const dx=x-was[0],dy=y-was[1]
    if(!dragged&&Math.hypot(dx,dy)<3)return
    dragged=true;hover=null
    if(pointers.size===2){
      const [a,b]=[...pointers.entries()].find(([id])=>id!==e.pointerId)[1]
      zoom(Math.hypot(x-a,y-b)/(Math.hypot(was[0]-a,was[1]-b)||1),(x+a)/2,(y+b)/2)
    }else if(e.shiftKey||target.zoom>2){
      target.x-=(dx*X+dy*Y/S)/k;target.y-=(dy*X/S-dx*Y)/k
    }else{target.az+=dx*.009;target.tilt=clamp(target.tilt+dy*.007,.24,1.45)}
    pointers.set(e.pointerId,[x,y])
  }
  canvas.onpointerup=e=>{
    const obj=pick(e.offsetX,e.offsetY)
    if(!dragged){
      if(obj?.children)setFocus(obj)
      else if(focus!==scene)level(focus.level)
    }
    pointers.delete(e.pointerId);hover=null
  }
  canvas.onpointercancel=e=>pointers.delete(e.pointerId)
  canvas.onpointerleave=()=>{hover=null;needs=true}
  canvas.onwheel=e=>{
    if(!e.ctrlKey&&Math.abs(e.deltaY)>0&&innerWidth<=740)return
    if(!e.ctrlKey&&!e.altKey&&Math.abs(e.deltaY)>0)return
    e.preventDefault()
    zoom(Math.exp(-.009*e.deltaY),e.offsetX,e.offsetY)
  }
  function reset(){target.az=.59;level(0)}
  function scatterAgain(value){seed=value;scene=scatter(value);reset()}
  return {frame,zoom,level,reset,scatterAgain,dispose:()=>observer.disconnect(),snapshot:()=>({seed,path:path.slice(1).map(p=>p.id),camera:{...camera}}),
    restore(s){scatterAgain(s.seed);for(const i of s.path)setFocus(focus.children[i]);Object.assign(target,s.camera)}}
}
