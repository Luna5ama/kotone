import * as T from "three";
import { noise as noiseAt } from "./particles.js";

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

// The nebula and stars use world directions, with no camera translation. Only
// the foreground dust moves past the keyboard as we travel along the score.
export function sky(uniforms) {
  const mesh = new T.Mesh(
    new T.PlaneGeometry(2, 2),
    new T.ShaderMaterial({
      uniforms,
      depthTest: false,
      depthWrite: false,
      vertexShader: `
      uniform mat4 inverseProjection;
      varying vec3 ray;
      void main() {
        ray = (inverseProjection * vec4(position.xy,1.,1.)).xyz * mat3(viewMatrix);
        gl_Position = vec4(position.xy,1.,1.);
      }
    `,
      fragmentShader: `
      varying vec3 ray;
      uniform vec3 tint;
      ${noise}
      float clouds(vec2 p) {
        float f=0., amp=.53;
        for (int i=0; i<6; i++) {
          f+=amp*field(p);
          p=mat2(1.71,1.24,-1.24,1.71)*p+4.1;
          amp*=.5;
        }
        return f;
      }
      void main() {
        vec3 d=normalize(ray);
        vec2 p = vec2(d.x+.38*d.z, .84*d.y-.54*d.z);
        float warp = .83*clouds(p*4.7+1.6)+.17*field(d.zx*6.9);
        float gas = clouds(p*vec2(5.,12.) + 2.1*warp + d.z*2.);
        float veil = clouds(d.zy*vec2(6.,14.) + d.x*10. + gas*1.7 + .4*field(d.xz*8.));
        float band = p.y-.26*d.x+.29*(warp-.5);
        float glow = exp(-6.2*abs(band)) * smoothstep(.21,.76,gas);
        float filament = exp(-25.*abs(band+.18*(gas-.45)));
        float lanes = smoothstep(.26,.73,veil);
        vec3 cool = mix(vec3(.18,.36,.89), tint, .24);
        vec3 mist = mix(vec3(.52,.21,.68), cool, smoothstep(.2,.7,warp+.33*d.x));
        vec3 col = vec3(.0018,.0026,.006);
        col += mist * ((.039*glow+.021*filament*gas)*(.3+lanes)+.010*veil*veil);
        col += vec3(.009,.015,.038) * pow(max(veil-.35,0.)*1.45,2.);
        col += (hash(gl_FragCoord.xy)-.5)*.001;
        gl_FragColor=vec4(col,1.);
        ${output}
      }`,
    }),
  );
  mesh.frustumCulled = false;
  mesh.renderOrder = -10;
  return mesh;
}

export function stars(uniforms) {
  const geometry = new T.BufferGeometry();
  const count = 32000;
  const position = new T.BufferAttribute(new Float32Array(count * 3), 3);
  const type = new T.BufferAttribute(new Float32Array(count * 2), 2);
  for (let i = 0; i < count; i++) {
    const y = noiseAt(i * 4) * 2 - 1;
    const radius = Math.sqrt(1 - y * y);
    const angle = noiseAt(i * 4 + 1) * 2 * Math.PI;
    position.setXYZ(i, radius * Math.cos(angle), y, radius * Math.sin(angle));
    type.setXY(i, noiseAt(i * 4 + 2) ** 7, noiseAt(i * 4 + 3));
  }
  geometry.setAttribute("position", position);
  geometry.setAttribute("star", type);
  const mesh = new T.Points(
    geometry,
    new T.ShaderMaterial({
      uniforms,
      blending: T.AdditiveBlending,
      depthTest: false,
      depthWrite: false,
      vertexShader: `
      attribute vec2 star;
      uniform float pixelRatio, skyScale;
      varying vec3 light;
      varying float size;
      void main() {
        gl_Position = projectionMatrix*vec4(mat3(viewMatrix)*position,1.);
        size = 2.8 + 8.*star.x;
        gl_PointSize = size*max(pixelRatio,.85)*mix(.78,1.,skyScale);
        vec3 color = mix(vec3(.37,.57,1.),vec3(1.,.84,.69),pow(star.y,3.));
        light = color*(.053+.64*star.x)*skyScale;
      }`,
      fragmentShader: `
      varying vec3 light;
      varying float size;
      void main() {
        vec2 p = (gl_PointCoord-.5)*size;
        float r2 = dot(p,p);
        float core = exp(-r2*(2.45-.095*size));
        float halo = exp(-r2*.18)*.044;
        gl_FragColor = vec4(light*(core+halo),1.);
        ${output}
      }`,
    }),
  );
  mesh.frustumCulled = false;
  mesh.renderOrder = -9;
  return mesh;
}

export function glass(uniforms, dark, length) {
  return new T.ShaderMaterial({
    uniforms: { ...uniforms, halfLength: { value: length / 2 } },
    transparent: true,
    depthWrite: true,
    defines: { DARK: dark ? 1 : 0 },
    vertexShader: `
      attribute float strike;
      attribute vec3 strikeColor;
      varying vec3 local, world, n, glowColor;
      varying float heat;
      void main() {
        local = position;
        heat = strike;
        glowColor = strikeColor;
        mat4 model = modelMatrix * instanceMatrix;
        world = (model*vec4(position,1.)).xyz;
        n = normalize(mat3(model)*normal);
        gl_Position=projectionMatrix*viewMatrix*vec4(world,1.);
      }`,
    fragmentShader: `
      uniform vec3 tint;
      uniform float halfLength, resonance;
      varying vec3 local, world, n, glowColor;
      varying float heat;
      void main() {
        vec3 N = normalize(n);
        vec3 V = normalize(cameraPosition-world);
        vec3 R = reflect(-V,N);
        float fresnel = pow(1.-clamp(dot(N,V),0.,1.),3.);
        float face = max(N.y,0.);
        float pos = clamp(.5+.5*local.z/halfLength,0.,1.);
        // Distance to the second nearest side of the box separates the narrow
        // rounded rim from the flat front and side faces, even at low angles.
        vec3 bounds = vec3(${dark ? ".30,.34" : ".457,.43"},halfLength);
        vec3 d = bounds-abs(local);
        float border = max(min(d.x,d.y),min(d.z,max(d.x,d.y)));
        float rim = 1.-smoothstep(.036,.128,border);
        float height = local.y / bounds.y * .5 + .5;
        float strip = exp(-28.*abs(R.y-.63+.25*R.x-.12*sin(world.x*.19)));
        float soft = smoothstep(-.22,.84,R.y+.16*R.x);
        float inner = pow(abs(local.x) / bounds.x,4.) * face;
        float bevel = smoothstep(.015,.24,1.-max(max(abs(N.x),abs(N.y)),abs(N.z)));
        float band = exp(-18.*abs(height-.18));
        #if DARK == 1
          vec3 base = vec3(.003,.008,.019)*(.65+.61*face+.8*pos);
          base += vec3(.16,.28,.54)*(.046*inner+.087*rim+.088*fresnel+.058*strip);
          base += vec3(.15,.29,.59)*(.14*bevel+.034*band);
          float alpha = .84;
        #else
          vec3 base = vec3(.50,.72,1.)*(.023+.04*height+.07*face+.09*pos*face+.04*soft);
          base *= .49+.51*smoothstep(.38,.77,pos);
          base += vec3(.34,.55,.94)*(.12*inner+.15*rim+.063*fresnel+.065*strip);
          base += vec3(.43,.68,1.)*(.28*bevel+.13*band);
          float alpha = .28+.16*face;
        #endif
        vec3 glow = mix(glowColor,vec3(.56,.78,1.),.10+.18*rim);
        vec3 col = base + glow*heat*(.76+.93*exp(-3.*pos)+.12*resonance);
        col += vec3(.42,.65,1.)*(.096*pow(fresnel,3.)+.095*rim*strip);
        col += tint*.018*pow(1.-pos,3.);
        gl_FragColor=vec4(col,min(1.,alpha+.11*fresnel+.22*rim+.24*heat));
        ${output}
      }`,
  });
}

export function beams(uniforms) {
  return new T.ShaderMaterial({
    uniforms,
    transparent: true,
    depthWrite: true,
    vertexShader: `
      varying vec3 n, local, beamColor;
      varying float distanceZ, strength;
      uniform float head;
      attribute float strengthIn;
      attribute vec3 colorIn;
      void main() {
        vec4 w=modelMatrix*instanceMatrix*vec4(position,1.);
        distanceZ=head-w.z;
        strength=strengthIn;
        beamColor=colorIn;
        local=position;
        n=normalize(normal);
        gl_Position=projectionMatrix*viewMatrix*w;
      }`,
    fragmentShader: `
      varying vec3 n, local, beamColor;
      varying float distanceZ, strength;
      uniform vec3 tint;
      void main() {
        float d=abs(distanceZ);
        float haze=smoothstep(34.,102.,d);
        float fade=1.-haze;
        float alpha=fade*fade*(3.-2.*fade);
        if (alpha < .002) discard;
        float body=.58+.42*exp(-d*.033);
        vec3 color = mix(beamColor*beamColor*1.26,vec3(.37,.66,1.),.032+.29*abs(n.x)+.15*max(0.,-local.x));
        float core = 1.-smoothstep(.0,1.1,d);
        vec3 col = color*(.46+.48*max(0.,n.y)+strength*.63)*body;
        col += core*vec3(.24,.41,.66)+beamColor*.15*(1.-smoothstep(.25,.44,abs(local.x)));
        vec3 mist = mix(vec3(.04,.08,.18),tint,.22);
        col = mix(col,mist,haze*.62);
        gl_FragColor=vec4(col,alpha);
        ${output}
      }`,
  });
}

// Camera-facing glows and fine sparks share one dynamic vertex buffer.
export function lights(uniforms, capacity) {
  const geometry = new T.BufferGeometry();
  for (const [name, size] of [
    ["position", 3],
    ["params", 4],
    ["color", 3],
  ])
    geometry.setAttribute(
      name,
      new T.BufferAttribute(new Float32Array(size * capacity), size).setUsage(T.DynamicDrawUsage),
    );
  const material = new T.ShaderMaterial({
    uniforms,
    blending: T.AdditiveBlending,
    transparent: true,
    depthWrite: false,
    vertexShader: `
      attribute vec4 params;
      attribute vec3 color;
      uniform float pixels, pixelRatio;
      varying vec3 v, vColor;
      void main() {
        vec4 eye = modelViewMatrix * vec4(position,1.);
        gl_Position = projectionMatrix * eye;
        float diameter = params.x*pixels/max(1.,-eye.z);
        gl_PointSize = params.w > .5 ? clamp(diameter,2.6*pixelRatio,6.*pixelRatio) : clamp(diameter,1.,360.);
        v=params.yzw;
        vColor=color;
      }`,
    fragmentShader: `
      varying vec3 v, vColor;
      void main() {
        vec2 p=gl_PointCoord*2.-1.;
        float r2=dot(p,p);
        if(r2>1.) discard;
        float glow=v.z>.5 ? exp(-5.3*r2) : pow(max(0.,1.-sqrt(r2)),3.);
        vec3 c=mix(vColor,vec3(.85,.96,1.),v.y);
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
    put(x, y, z, radius, power, white = 0, spark = false, color = null) {
      if (count >= capacity || power <= 0.0001) return;
      const c = color || uniforms.tint.value;
      geometry.attributes.position.setXYZ(count, x, y, z);
      geometry.attributes.color.setXYZ(count, c.r, c.g, c.b);
      geometry.attributes.params.setXYZW(count++, radius, power, white, spark ? 1 : 0);
    },
    finish() {
      for (const attr of Object.values(geometry.attributes)) {
        attr.clearUpdateRanges();
        attr.addUpdateRange(0, count * attr.itemSize);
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
