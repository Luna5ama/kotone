import * as T from "three";

// All light calculations below are in linear RGB, including the emissive values above 1.
const noise = `
float hash(vec2 p) {
  vec3 p3 = fract(vec3(p.xyx)*vec3(.1031, .1030, .0973));
  p3 += dot(p3,p3.yzx+33.33);
  return fract((p3.x+p3.y)*p3.z);
}
float field(vec2 uv) {
  vec2 a=floor(uv), f=fract(uv);
  f=f*f*(3.-2.*f);
  return mix(mix(hash(a),hash(a+vec2(1,0)),f.x),
             mix(hash(a+vec2(0,1)),hash(a+1.),f.x),f.y);
}
`;
const output = `
  #include <tonemapping_fragment>
  #include <colorspace_fragment>
`;

export function sky(uniforms) {
  const mesh = new T.Mesh(
    new T.PlaneGeometry(2, 2),
    new T.ShaderMaterial({
      uniforms,
      depthTest: false,
      depthWrite: false,
      vertexShader: `
      varying vec2 q;
      void main() { q = uv; gl_Position = vec4(position.xy,1.,1.); }
    `,
      fragmentShader: `
      varying vec2 q;
      uniform vec3 tint;
      uniform float clock, bass, energy, drift;
      ${noise}
      void main() {
        vec2 v = q-.5;
        vec2 p = vec2(4.8*v.x, 3.6*v.y);
        p += vec2(.12*sin(clock*.08),.017*drift);
        float f = 0., amp = .55;
        for(int i=0; i<5; i++){
          f += amp*field(p);
          p = mat2(1.71,1.24,-1.24,1.71)*p+4.1;
          amp *= .48;
        }
        float cloud = smoothstep(.18,.94,f)*exp(-5.*abs(v.y+.045+.18*v.x-.10*f));
        float hue = smoothstep(-.3,.35,v.x);
        vec3 mist = mix(tint.bgr*.32 + tint*.7, tint, hue);
        vec3 col = vec3(.0012,.0018,.0044);
        col += mist * (cloud*(.072+.026*bass)+.015*exp(-6.*length(v)));
        col *= 1.-.63*smoothstep(.22,.73,length(v));
        col += (hash(gl_FragCoord.xy)-.5)*.0008;
        gl_FragColor=vec4(col,1.);
        ${output}
      }`,
    }),
  );
  mesh.frustumCulled = false;
  mesh.renderOrder = -10;
  return mesh;
}

export function glass(uniforms, dark) {
  return new T.ShaderMaterial({
    uniforms,
    transparent: true,
    depthWrite: true,
    defines: { DARK: dark ? 1 : 0 },
    vertexShader: `
      attribute float strike;
      varying vec3 local, world, n;
      varying float heat;
      void main() {
        local = position;
        heat = strike;
        mat4 model = modelMatrix * instanceMatrix;
        vec3 p = position;
        float grain=sin(p.x*15.+p.z*5.)*cos(p.z*12.-p.x*6.);
        p += normal*(.007*grain);
        world = (model*vec4(p,1.)).xyz;
        n = normalize(mat3(model)*normal);
        gl_Position=projectionMatrix*viewMatrix*vec4(world,1.);
      }`,
    fragmentShader: `
      uniform vec3 tint;
      uniform float energy;
      varying vec3 local, world, n;
      varying float heat;
      ${noise}
      void main() {
        vec2 uv = local.xz + vec2(local.y*.7,world.x*.16);
        vec2 cell = floor(uv*vec2(6.,4.));
        float facet = hash(cell+step(fract(uv.x*6.),fract(uv.y*4.))*.375)-.5;
        float fine = hash(floor(uv*230.))-.5;
        vec3 roughNormal = normalize(cross(dFdx(world),dFdy(world)));
        vec3 N = normalize(mix(n,roughNormal,.22)+vec3(facet*.09+fine*.065,.0,field(uv*16.)*.08-.04));
        vec3 V = normalize(cameraPosition-world);
        float fresnel=pow(1.-max(0.,dot(N,V)),3.);
        float face=max(N.y,0.);
        float len = ${dark ? "2.05" : "3.28"};
        float pos = local.z/len*.5+.5;
        float rim = 1.-smoothstep(.0,.092,min(${dark ? ".30" : ".457"}-abs(local.x),len-abs(local.z)));
        float edge = smoothstep(.32,.64,abs(N.x)+.65*abs(N.z));
        float side = pow(max(0.,dot(N,normalize(vec3(-.36,.72,.57)))),6.);
        float sparkle = pow(max(0.,dot(reflect(-V,N),normalize(vec3(-.3,.66,-.69)))),12.);
        float pooling = (.028+.12*face+.054*side+pos*.15+.058*facet+.043*fine);
        vec3 base = vec3(.57,.73,1.)*pooling;
        // Simulate light trapped inside the frosted slab and a bright polished bevel.
        #if DARK == 1
          base = vec3(.007,.012,.029)*(.32+.9*face+.25*facet+.17*fine);
          base += vec3(.026,.048,.117)*(rim+fresnel+sparkle*.45);
        #else
          base *= mix(.59,1.,smoothstep(.52,.75,pos));
          base += vec3(.14,.23,.39)*(rim+.68*fresnel+sparkle*.7);
        #endif
        base *= 1.-.5*edge;
        vec3 internal = mix(tint,vec3(.73,.9,1.),.16+.35*rim);
        float hot = .6+1.3*exp(-3.*pos)+.2*energy;
        vec3 col=mix(base,internal*hot,clamp(heat*1.7,.0,1.))+tint*(.015+heat*hot);
        col+=vec3(.14,.23,.49)*pow(fresnel,3.);
        col += tint*.044*pow(1.-pos,3.) + tint*.035*rim;
        gl_FragColor=vec4(col,clamp(.75+.21*fresnel+.13*rim+.12*heat+.045*facet,.69,1.));
        ${output}
      }`,
  });
}

export function beams(uniforms) {
  return new T.ShaderMaterial({
    uniforms,
    vertexShader: `
      varying vec3 n, local;
      varying float distanceZ, strength;
      uniform float head;
      attribute float strengthIn;
      void main() {
        vec4 w=modelMatrix*instanceMatrix*vec4(position,1.);
        distanceZ=head-w.z;
        strength=strengthIn;
        local=position;
        n=normalize(normal);
        gl_Position=projectionMatrix*viewMatrix*w;
      }`,
    fragmentShader: `
      varying vec3 n, local;
      varying float distanceZ, strength;
      uniform vec3 tint;
      void main() {
        float d=abs(distanceZ);
        float fade=(1.-smoothstep(42.,107.,d))*(.58+.42*exp(-d*.033));
        vec3 color = mix(tint*tint*1.72,vec3(.37,.66,1.),.032+.29*abs(n.x)+.15*max(0.,-local.x));
        float core = 1.-smoothstep(.0,.75,d);
        vec3 col = color*(.55+.63*max(0.,n.y)+strength*.85);
        col += core*vec3(1.3,2.1,2.7)+tint*.21*(1.-smoothstep(.25,.44,abs(local.x)));
        col = mix(vec3(.002,.003,.009),col,fade);
        gl_FragColor=vec4(col,1.);
        ${output}
      }`,
  });
}

// Camera-facing glows and fine sparks share one dynamic vertex buffer.
export function lights(uniforms, capacity) {
  const geometry = new T.BufferGeometry();
  for (const name of ["position", "params"])
    geometry.setAttribute(
      name,
      new T.BufferAttribute(new Float32Array(3 * capacity), 3).setUsage(T.DynamicDrawUsage),
    );
  const material = new T.ShaderMaterial({
    uniforms,
    blending: T.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    vertexShader: `
      attribute vec3 params;
      uniform float pixels;
      varying vec2 v;
      void main() {
        vec4 eye = modelViewMatrix * vec4(position,1.);
        gl_Position = projectionMatrix * eye;
        gl_PointSize=clamp(params.x*pixels/max(1.,-eye.z),1.,360.);
        v=params.yz;
      }`,
    fragmentShader: `
      uniform vec3 tint;
      varying vec2 v;
      void main() {
        vec2 p=gl_PointCoord*2.-1.;
        float r2=dot(p,p);
        if(r2>1.) discard;
        float glow=pow(max(0.,1.-sqrt(r2)),3.);
        vec3 c=mix(tint,vec3(.85,.96,1.),v.y);
        gl_FragColor=vec4(c*v.x*glow,1.);
        ${output}
      }`,
  });
  const mesh = new T.Points(geometry, material);
  mesh.frustumCulled = false;
  mesh.renderOrder = 6;
  let count = 0;
  return {
    mesh,
    put(x, y, z, radius, power, white = 0) {
      if (count >= capacity || power <= 0.0001) return;
      geometry.attributes.position.setXYZ(count, x, y, z);
      geometry.attributes.params.setXYZ(count++, radius, power, white);
    },
    finish() {
      for (const attr of Object.values(geometry.attributes)) {
        attr.clearUpdateRanges();
        attr.addUpdateRange(0, count * 3);
        attr.needsUpdate = true;
      }
      geometry.setDrawRange(0, count);
      count = 0;
    },
  };
}

// The keyboard and near notes stay sharp. Only distant parts of the score defocus.
export function focusShader(camera) {
  return new T.ShaderMaterial({
    uniforms: {
      tDiffuse: { value: null },
      depth: { value: null },
      lens: { value: new T.Vector2(camera.near, camera.far) },
      focalDistance: { value: 55 },
    },
    depthTest: false,
    depthWrite: false,
    vertexShader: `
      varying vec2 vUv;
      void main() { vUv=uv; gl_Position=vec4(position.xy,0.,1.); }`,
    fragmentShader: `
      varying vec2 vUv;
      uniform sampler2D tDiffuse, depth;
      uniform vec2 lens;
      uniform float focalDistance;
      void main() {
        float z=texture2D(depth,vUv).r;
        float d=lens.x*lens.y / (lens.y - z*(lens.y-lens.x));
        vec4 center=texture2D(tDiffuse,vUv);
        float radius=2.7*smoothstep(9.,59.,d-focalDistance);
        if (radius<.18 || z>=1.) { gl_FragColor=center; return; }
        vec2 dx=radius / vec2(textureSize(tDiffuse,0));
        vec4 sum=center*2.;
        for(int i=0; i<10; i++) {
          float angle=float(i)*2.399963;
          vec2 tap=vec2(cos(angle),sin(angle))*sqrt((float(i)+.5)*.1);
          sum+=textureLod(tDiffuse,vUv+dx*tap,0.);
        }
        gl_FragColor=sum/12.;
      }`,
  });
}
