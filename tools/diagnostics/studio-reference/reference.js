// Test adapter only. Shaders are the unmodified upstream GLSL (includes expanded).
// Matches App.tsx uniforms and GLUtils.ts RGBA16F + LINEAR pass textures.
const canvas = document.querySelector('canvas');
const status = document.querySelector('#status');
const gl = canvas.getContext('webgl2', {alpha:false, antialias:false, preserveDrawingBuffer:true});
if (!gl || !gl.getExtension('EXT_color_buffer_float')) throw Error('WebGL2 float rendering unavailable');
gl.disable(gl.DITHER);
async function source(path) {
  const response = await fetch('/source/shaders/' + path);
  if (!response.ok) throw Error('Missing shader: ' + path);
  let s = await response.text();
  for (const match of [...s.matchAll(/#include ['"]\.\/(.*?)['"]/g)]) s = s.replace(match[0], await source(match[1]));
  return s;
}
function shader(type, src) {
  const s = gl.createShader(type); gl.shaderSource(s, src); gl.compileShader(s);
  if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) throw Error(gl.getShaderInfoLog(s));
  return s;
}
let programs;
function program(v, f) {
  const p = gl.createProgram(); gl.attachShader(p, shader(gl.VERTEX_SHADER,v)); gl.attachShader(p,shader(gl.FRAGMENT_SHADER,f)); gl.linkProgram(p);
  if (!gl.getProgramParameter(p,gl.LINK_STATUS)) throw Error(gl.getProgramInfoLog(p));
  return p;
}
const vertices = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER,vertices);
gl.bufferData(gl.ARRAY_BUFFER,new Float32Array([-1,-1,1,-1,-1,1,-1,1,1,-1,1,1]),gl.STATIC_DRAW);
function render(p, fbo, uniforms, textures = {}) {
  gl.bindFramebuffer(gl.FRAMEBUFFER,fbo); gl.viewport(0,0,canvas.width,canvas.height); gl.useProgram(p);
  const a = gl.getAttribLocation(p,'a_position'); gl.bindBuffer(gl.ARRAY_BUFFER,vertices); gl.enableVertexAttribArray(a); gl.vertexAttribPointer(a,2,gl.FLOAT,false,0,0);
  let unit = 0;
  for (let i=0; i<gl.getProgramParameter(p,gl.ACTIVE_UNIFORMS); i++) {
    const info=gl.getActiveUniform(p,i), key=info.name.replace(/\[0\]$/,''), loc=gl.getUniformLocation(p,info.name);
    if (key in textures) {gl.activeTexture(gl.TEXTURE0+unit); gl.bindTexture(gl.TEXTURE_2D,textures[key]); gl.uniform1i(loc,unit++); continue;}
    if (!(key in uniforms)) continue;
    const v=uniforms[key];
    if (info.type===gl.INT || info.type===gl.BOOL || info.type===gl.SAMPLER_2D) gl.uniform1i(loc,v);
    else if(info.type===gl.FLOAT) Array.isArray(v)?gl.uniform1fv(loc,v):gl.uniform1f(loc,v);
    else if(info.type===gl.FLOAT_VEC2)gl.uniform2fv(loc,v);
    else if(info.type===gl.FLOAT_VEC4)gl.uniform4fv(loc,v);
  }
  gl.drawArrays(gl.TRIANGLES,0,6);
  const error=gl.getError(); if(error)throw Error('GL error '+error);
}
function target() {
  const texture=gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D,texture);
  gl.texImage2D(gl.TEXTURE_2D,0,gl.RGBA16F,canvas.width,canvas.height,0,gl.RGBA,gl.FLOAT,null);
  for(const p of [gl.TEXTURE_MIN_FILTER,gl.TEXTURE_MAG_FILTER])gl.texParameteri(gl.TEXTURE_2D,p,gl.LINEAR);
  for(const p of [gl.TEXTURE_WRAP_S,gl.TEXTURE_WRAP_T])gl.texParameteri(gl.TEXTURE_2D,p,gl.CLAMP_TO_EDGE);
  const fbo=gl.createFramebuffer();gl.bindFramebuffer(gl.FRAMEBUFFER,fbo);gl.framebufferTexture2D(gl.FRAMEBUFFER,gl.COLOR_ATTACHMENT0,gl.TEXTURE_2D,texture,0);
  if(gl.checkFramebufferStatus(gl.FRAMEBUFFER)!==gl.FRAMEBUFFER_COMPLETE)throw Error('Incomplete framebuffer');
  return {fbo,texture};
}
const defaults={refThickness:20,refFactor:1.4,refDistance:0.05,refDispersion:7,refFresnelRange:30,refFresnelHardness:20,refFresnelFactor:20,glareRange:30,glareHardness:20,glareFactor:90,glareConvergence:50,glareOppositeFactor:80,glareAngle:-45,blurRadius:1,blurEdge:true,tint:{r:255,g:255,b:255,a:0},shadowExpand:25,shadowFactor:15,shadowPosition:{x:0,y:-10},shapeRoundness:5};
window.renderCase=async c=>{
  await ready;
  const p={...defaults,...c.controls}, k=c.scale, W=Math.round((c.canvasWidth||600)*k), H=Math.round(600*k);
  canvas.width=W;canvas.height=H;
  const w=c.width*k,h=c.height*k,x=(W-w)/2+(c.offsetX||0),y=(H-h)/2+(c.offsetY||0),r=c.radius*k;
  const weights=[],sigma=p.blurRadius/3;
  for(let i=0;i<=p.blurRadius;i++)weights.push(p.blurRadius===0?1:Math.exp(-0.5*i*i/(sigma*sigma)));
  const sum=weights[0]+2*weights.slice(1).reduce((a,b)=>a+b,0);
  const u={u_resolution:[W,H],u_dpr:k,u_mouseSpring:[x+w/2,H-y-h/2],u_shapeWidth:c.width,u_shapeHeight:c.height,u_shapeRadius:c.radius,u_shapeRoundness:p.shapeRoundness,u_mergeRate:0.05,u_showShape1:0,u_bgType:c.background??1,u_shadowExpand:p.shadowExpand,u_shadowFactor:p.shadowFactor/100,u_shadowPosition:[-p.shadowPosition.x,-p.shadowPosition.y],u_blurRadius:p.blurRadius,u_blurWeights:weights.map(v=>v/sum),u_tint:[p.tint.r/255,p.tint.g/255,p.tint.b/255,p.tint.a],u_blurEdge:p.blurEdge?1:0,STEP:9};
  for (const key of ['refThickness','refFactor','refDistance','refDispersion','refFresnelRange','glareRange']) u['u_'+key]=p[key];
  for (const key of ['refFresnelHardness','refFresnelFactor','glareHardness','glareFactor','glareConvergence','glareOppositeFactor'])u['u_'+key]=p[key]/100;
  u.u_glareAngle=p.glareAngle*Math.PI/180;
  render(programs.bg,null,{...u,u_shadowFactor:0});
  const background=canvas.toDataURL('image/png');
  const a=target(),b=target(),d=target();
  render(programs.bg,a.fbo,u);
  render(programs.hblur,b.fbo,u,{u_prevPassTexture:a.texture});
  render(programs.vblur,d.fbo,u,{u_prevPassTexture:b.texture});
  render(programs.main,null,u,{u_bg:a.texture,u_blurredBg:d.texture});
  const reference=canvas.toDataURL('image/png');
  for(const t of [a,b,d]){gl.deleteFramebuffer(t.fbo);gl.deleteTexture(t.texture);}
  const spec={...c,rect:[x,y,w,h,r],controls:p,canvas:[W,H],renderer:gl.getParameter(gl.RENDERER),version:gl.getParameter(gl.VERSION),referenceCommit:'f7b28c36305a862f5cffed3ddd51511cf1204f56'};
  const response=await fetch('/capture',{method:'POST',headers:{'Content-Type':'application/json'},body:JSON.stringify({name:c.name,background,reference,case:spec})});
  if(!response.ok)throw Error('Capture failed '+response.status);
  status.textContent='Captured '+c.name+'\n'+JSON.stringify(spec,null,2);
  return {name:c.name,rect:spec.rect,canvas:spec.canvas};
};
window.runSuite=async()=>{
 const result=[];
 for(const k of [1,1.5,2])result.push(await renderCase({name:'square-'+String(k).replace('.','-'),scale:k,width:200,height:200,radius:80}));
 result.push(await renderCase({name:'square-fractional',scale:1.5,width:200,height:200,radius:80,offsetX:0.25,offsetY:0.5}));
 result.push(await renderCase({name:'square-blur12',scale:1.5,width:200,height:200,radius:80,controls:{blurRadius:12}}));
 result.push(await renderCase({name:'square-no-shadow',scale:1.5,width:200,height:200,radius:80,controls:{shadowFactor:0,blurRadius:0}}));
 result.push(await renderCase({name:'dock',scale:1.5,canvasWidth:1000,width:800,height:72,radius:26}));
 result.push(await renderCase({name:'capsule',scale:1.5,width:160,height:32,radius:16}));
 return result;
};
const ready=(async()=>{
  const v=await source('vertex.glsl'); programs={};
  for(const [key,file] of Object.entries({bg:'fragment-bg.glsl',hblur:'fragment-bg-hblur.glsl',vblur:'fragment-bg-vblur.glsl',main:'fragment-main.glsl'}))programs[key]=program(v,await source(file));
  status.textContent='Ready. Original shaders compiled successfully.';
})().catch(e=>{status.textContent=e.stack;throw e;});
