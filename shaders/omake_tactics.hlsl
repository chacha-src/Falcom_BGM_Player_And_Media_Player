// おまけタクティクス HLSL
// fxc: shaders\compile_shaders.cmd → res\cso\tac_*.cso（埋め込み）。無ければ実行時にこのファイルを D3DCompile。

cbuffer Frame : register(b0)
{
	row_major float4x4 VP;
	row_major float4x4 LightVP;
	float4 Eye;      // xyz=視点 w=時間
	float4 LightDir; // xyz=光源方向(面→光) w=影有効
	float4 Fog;      // x=開始 y=終了 z=高さ霧 w=影テクセル
	float4 FogColor;
	float4 Screen;   // w,h,1/w,1/h
	float4 SkyAmb;   // rgb=空の環境光 w=強さ
	float4 GndAmb;   // rgb=地面の環境光 w=トゥーン段階の硬さ
	float4 Q;        // x=段(0軽 1標準 2高 3超綺麗 4超軽量 5最高 6限界突破) y=テッセ係数 z=変位 w=被写界
	float4 Sight;    // x=明瞭な半径 y=ステージ番号 z=人数 w=有効
	float4 Ally[16]; // xy=味方のワールドxz z=有効
	float4 CamNear;  // x=視線方向で消す深さ y=ここから残す。0 なら無効 w=不透明帯の上端
	float4 CamFwd;   // xyz=今のカメラ前方 w=着弾の画面衝撃 (0..1)
	float4 Wx;       // x=天候 y=時刻。地面の反射に使う。z=画質の連続段(rank)
	row_major float4x4 ReflectVP;
	float4 ReflectInfo; // x=映す y=床の高さ z=反射パス(1=上面を捨てる 2=上面も残す) w=ぼかし幅
	row_major float4x4 InvVP;
	float4 Hole0; // xyz=キャラ w=半径（0なら部分くり抜きなし）
	float4 Hole1; // xyz=カーソル w=有効
	float4 Hole2; // x=不透明帯の下端 y=他レイヤー透かし z=ゴーストパス w=周辺半径
	float4 FxNow; // x=クリティカル画面 y=妖精画面 z=稲妻光 w=地面跡有効
	float4 FxMore; // x=地面濡れ y=地震 z=カット中 w=ポートレート
	float4 Flood;  // x=水面の高さ y=有効 z=視点が水中(0..1)
	float4 Field;  // x=高重力 y=低反発 z=断層 w=凍土
};
cbuffer Obj : register(b1)
{
	row_major float4x4 World;
	float4 Tint;     // rgb=乗算 a=不透明度
	float4 Params;   // x=輪郭幅 y=モード z=発光 w=色相回転
	float4 Extra;    // x=ディゾルブ y=白フラッシュ z=リム w=揺れ（Skin スロットは OutlineColor.a）
	float4 OutlineColor;
	float4 WetSim;   // x=雨粒直撃密度 y=体・衣装の浸潤度 z=下半身・裾保水量 w=個体seed
	float4 ClimSimA; // x=寒冷赤らみ y=猛暑火照り・発汗 z=降灰黒ずみ w=砂塵付着
	float4 ClimSimB; // x=積雪・霜付着 y=濃霧結露 z=上方からの乾燥進行度 w=灰砂の雨洗い流し水筋
};
cbuffer Bones : register(b2)
{
	row_major float4x4 Bones[64];
};
// 残った波紋。x=位置 z=位置 y=発生時刻 w=強さ。0 ならなし。リングは時間で広がる。
cbuffer Liquid : register(b3)
{
	float4 Rip[48];
};

// 画質の連続段。Q.x は粗段(整数)だが、Wx.z は 0.25 刻みの連続段で、段差をまたいでも滑らかに動く。
// 0超軽量 1軽量 2標準 3高 4超綺麗 5最高 6限界突破。限界突破は +10(=8.5)より上も伸びる。超軽量より下は負。
float QRank() { return Wx.z; }
float FloodCover(float worldY)
{
	if (Flood.y < 0.5) return 0.0;
	return saturate((Flood.x - worldY) * 0.95);
}
float QLerp(float rank, float v0, float v1, float v2, float v3, float v4, float v5, float v6, float vHi)
{
	if (rank <= 0.0) return v0 * saturate(1.0 + rank * 0.5);
	if (rank <= 1.0) return lerp(v0, v1, rank);
	if (rank <= 2.0) return lerp(v1, v2, rank - 1.0);
	if (rank <= 3.0) return lerp(v2, v3, rank - 2.0);
	if (rank <= 4.0) return lerp(v3, v4, rank - 3.0);
	if (rank <= 5.0) return lerp(v4, v5, rank - 4.0);
	if (rank <= 6.0) return lerp(v5, v6, rank - 5.0);
	return v6 + (vHi - v6) * ((rank - 6.0) / 2.5);
}

float TacGate(float s, float th)
{
	if (s <= th) return 0;
	float u = saturate((s - th) / (1.0 - th));
	return u * u * (3.0 - 2.0 * u);
}

// そよ風・強風・暴風・上下。式は以前の 8 サンプル平均のまま。
// 頂点と画素のたびに sin を回さず、フレーム定数を読む。ホーム・戦闘・デモで同じ。
cbuffer AirNow : register(b4)
{
	float4 AirB; // xy=そよ風 zw=強風+暴風
	float4 AirL; // x=上下 y=GustAmt z=風速m/s w=気温℃
	float4 AirHide0; // 折れて飛んだ木などの xz。x>=900 は空き
	float4 AirHide1;
};
float2 AirBreeze() { return AirB.xy; }
float2 AirMain() { return AirB.zw; }
float AirLift() { return AirL.x; }
float GustAmt() { return AirL.y; }
float RainFilm();

float3 FallLean(float3 w, float3 n, float amount)
{
	float2 dir = AirMain() + AirBreeze();
	float dl = length(dir);
	if (dl > 1e-4) dir /= dl;
	float g = saturate(length(AirMain()) / 2.70);
	float br = saturate(length(AirBreeze()) / 0.40);
	float hgt = saturate((w.y + 9.0) / 30.0);
	w.x += dir.x * (g * 1.25 + br * 0.35) * hgt * amount;
	w.z += dir.y * (g * 1.05 + br * 0.28) * hgt * amount;
	w.y += AirLift() * hgt * amount * 0.28;
	float flutter = sin(w.y * 1.85 + Eye.w * 3.4 + w.x * 0.45);
	w += n * flutter * (0.03 + g * 0.11) * saturate(amount * 1.4);
	return w;
}

float RippleH(float2 xz, float t, out float2 dh)
{
	float h = 0;
	dh = 0;
	[loop] for (int i = 0; i < 48; i++) {
		float s = Rip[i].w;
		if (s < 0.01) continue;
		float age = t - Rip[i].y;
		if (age < 0 || age > 3.8) continue;
		float2 d = xz - float2(Rip[i].x, Rip[i].z);
		float dist = length(d);
		float rad = age * 1.75;
		float ring = exp(-abs(dist - rad) * 3.4);
		float amp = s * ring * exp(-age * 0.42);
		float ph = (dist - rad) * 10.0;
		h += sin(ph) * amp * 0.085;
		dh += d / max(dist, 0.04) * cos(ph) * amp * 0.9;
	}
	return h;
}

Texture2D Tex : register(t0);
Texture2D ShadowMap : register(t1);
Texture2D DepthMap : register(t2); // グレード専用。近いほど 0、空は 1。
Texture2DArray Ground : register(t3); // 0..7 地面アルベド(a=AO) 8..15 法線。スロット表の外。
Texture2DArray Mat : register(t4);    // 樹皮・葉・岩・木材。各アルベドと法線。
	Texture2DArray Photo : register(t5);  // 0..16 実写アルベド(a>0.5で有効) 17..33 法線 34水 35水法線 36溶岩 37溶岩法線
Texture2D SphereMap : register(t6);   // 反射ベクトルの球体マップ
TextureCube EnvMap : register(t7);    // ステージの環境キューブ
Texture2D LiveRef : register(t8);     // キャラ・敵・上位レイヤーを映した反射
Texture2DArray Skin : register(t9);   // 敵・武具のアルベド。頂点色に乗せる
Texture2DArray GroundX : register(t10); // テーマごとの二枚目の地表
Texture2D GroundMarks : register(t14); // 引きずり跡・焦げ・踏み荒らし・凍結跡 (256x256)
SamplerState SL : register(s0);
SamplerComparisonState SC : register(s1);
SamplerState CL : register(s2);

struct VSIn { float3 p : POSITION; float3 n : NORMAL; float2 uv : TEXCOORD0; float4 c : COLOR0; };
struct VKIn { float3 p : POSITION; float3 n : NORMAL; float2 uv : TEXCOORD0; uint4 bi : BLENDINDICES; float4 bw : BLENDWEIGHT; };
struct PSIn { float4 pos : SV_POSITION; float3 w : TEXCOORD0; float3 n : TEXCOORD1; float2 uv : TEXCOORD2; float4 c : TEXCOORD3; float3 mapxz : TEXCOORD4; };

float hash21(float2 p) { return frac(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453); }
float2 hash22(float2 p)
{
	float2 q = float2(dot(p, float2(127.1, 311.7)), dot(p, float2(269.5, 183.3)));
	return frac(sin(q) * 43758.5453);
}
float vnoise(float2 p)
{
	float2 i = floor(p), f = frac(p);
	float a = hash21(i), b = hash21(i + float2(1, 0)), c = hash21(i + float2(0, 1)), d = hash21(i + float2(1, 1));
	float2 u = f * f * (3. - 2. * f);
	return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}
// 世界・気候のピクセル模様。最高〜限界突破ともこの4段で止める。上の段はテッセ・変位・被写界へ回す。
// 振幅和は 6段ぶんに揃える（0.9375 * 1.05）。頂点変位はテッセシェーダ側の別関数なので輪郭はここを変えない。
float fbm2(float2 p)
{
	float s = 0, a = .5;
	[unroll] for (int i = 0; i < 4; i++) { s += a * vnoise(p); p *= 2.03; a *= .5; }
	return s * 1.05;
}
// 平原・森・遺跡。形は残して細かい3段だけ省く。
float fbm3(float2 p)
{
	float s = 0, a = .5;
	[unroll] for (int i = 0; i < 3; i++) { s += a * vnoise(p); p *= 2.03; a *= .5; }
	return s * 1.125;
}
// 空と奈落用。大きな形は残し、細かい段は捨てる。重みを戻して濃さは揃える。
float fbmSky(float2 p)
{
	// 6段のうち、形を決める低い2段だけ。濃さは3段のときと同じに戻す。
	float s = 0, a = .5;
	[unroll] for (int i = 0; i < 2; i++) { s += a * vnoise(p); p *= 2.03; a *= .5; }
	return s * (0.875 / 0.75);
}
float2 CurlSky(float2 p)
{
	float e = 0.11;
	float n0 = fbmSky(p);
	float nx = fbmSky(p + float2(e, 0));
	float ny = fbmSky(p + float2(0, e));
	return float2(n0 - ny, nx - n0);
}

float2 Curl2(float2 p)
{
	float e = 0.11;
	// カールは法線の小さな揺れ。低い形の振幅は fbm2 と同じ。細さは最高で止める。
	float n0 = fbm3(p);
	float nx = fbm3(p + float2(e, 0));
	float ny = fbm3(p + float2(0, e));
	return float2(n0 - ny, nx - n0);
}

// 画面の位置から、カメラの世界視線を作る。空・奈落・ポストの模様はすべてこれに乗せる。
float3 WorldRay(float2 uv)
{
	float4 clip = float4(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0, 0.99, 1.0);
	float4 wp = mul(clip, InvVP);
	float3 p = wp.xyz / max(abs(wp.w), 1e-5);
	float3 d = p - Eye.xyz;
	float l = length(d);
	return l > 1e-5 ? d / l : float3(0, 0, 1);
}

// 視線が高さ h の水平面を貫く世界座標 xz。カメラを回しても地面や空の層に固定される。
float2 PlaneXZ(float3 rd, float h, float minSlope)
{
	float dy = rd.y;
	float s = abs(dy) < minSlope ? (dy < 0 ? -minSlope : minSlope) : dy;
	float dist = clamp((h - Eye.y) / s, -220.0, 220.0);
	return Eye.xz + rd.xz * dist;
}

float Sparkle(float2 xz, float t, float dens, float cut)
{
	float2 cell = floor(xz * dens);
	float h = hash21(cell);
	return step(cut, h) * (0.5 + 0.5 * sin(t * (6.2 + h * 9.0) + h * 40.0));
}

float CausAt(float2 xz, float t)
{
	float2 c1 = xz * 1.7 + t * float2(0.22, 0.08);
	float2 c2 = xz * 2.6 - t * float2(0.11, 0.18);
	float2 c3 = xz * 4.2 + t * float2(-0.14, 0.16);
	float a = saturate(sin(c1.x * 6.2) * sin(c1.y * 5.4) + sin(c2.x * 4.8) * sin(c2.y * 5.1));
	float b = saturate(sin(c3.x * 7.1) * sin(c3.y * 6.4));
	return pow(a, 2) + pow(b, 2) * 0.45;
}

float WaveAmp(float th)
{
	float amp = 0.16;
	if (th > 2.5 && th < 3.5) amp = 0.04;
	else if (th > 5.5 && th < 6.5) amp = 0.07;
	else if (th > 0.5 && th < 1.5) amp = 0.1;
	else if (th > 4.5 && th < 5.5) amp = 0.13;
	else if (th > 8.5 && th < 9.5) amp = 0.24;
	else if (th > 7.5 && th < 8.5) amp = 0.055;
	else if (th > 9.5 && th < 10.5) amp = 0.018;
	else if (th > 10.5 && th < 11.5) amp = 0.028;
	else if (th > 12.5 && th < 13.5) amp = 0.05;
	else if (th > 13.5 && th < 14.5) amp = 0.012;
	else if (th > 14.5 && th < 15.5) amp = 0.09;
	else if (th > 15.5) amp = 0.11;
	else if (th > 6.5) amp = 0.038;
	return amp;
}

void WaterWave(float2 xz, float t, float amp, out float h, out float2 dh)
{
	float2 wd = AirMain() + AirBreeze();
	float wdl = length(wd);
	wd = wdl > 1e-3 ? wd / wdl : float2(0.97, 0.24);
	float2 d1 = wd;
	float2 d2 = normalize(float2(-wd.y, wd.x) + wd * 0.42);
	float2 d3 = normalize(float2(wd.y, -wd.x) * 0.7 + wd * 0.5);
	float k1 = 1.35, k2 = 2.4, k3 = 4.1;
	float spd = 1.0 + saturate(max(AirL.z, 0.0) / 24.0) * 0.4;
	float f1 = k1 * dot(d1, xz) - t * 1.15 * spd;
	float f2 = k2 * dot(d2, xz) - t * 1.7 * spd;
	float f3 = k3 * dot(d3, xz) - t * 2.3 * spd;
	h = amp * (sin(f1) + 0.55 * sin(f2) + 0.28 * sin(f3));
	dh = amp * (d1 * k1 * cos(f1) + d2 * k2 * 0.55 * cos(f2) + d3 * k3 * 0.28 * cos(f3));
	dh += float2(sin(t * 0.65 + xz.x * 0.85), cos(t * 0.5 + xz.y * 0.75)) * amp * 1.4;
	float sea = 1.0 + saturate(max(AirL.z, 0.0) / 18.0);
	h *= sea;
	dh *= sea;
	float gust = GustAmt();
	h *= 1.0 + gust * 1.15;
	dh *= 1.0 + gust * 1.15;
	if (RainFilm() > 0.5) {
		h *= 1.65;
		dh *= 1.85;
		h += sin(xz.x * 9.2 + t * 7.4) * sin(xz.y * 8.1 - t * 6.2) * amp * 0.42;
		dh += float2(cos(xz.x * 9.2 + t * 7.4), -cos(xz.y * 8.1 - t * 6.2)) * amp * 1.6;
	}
	if (Q.x > 1.5 && !(Q.x > 3.5 && Q.x < 4.5)) {
		float2 d4 = normalize(float2(0.72, 0.69));
		float2 d5 = normalize(float2(-0.88, 0.42));
		float k4 = 6.6, k5 = 10.2;
		float f4 = k4 * dot(d4, xz) - t * 2.9;
		float f5 = k5 * dot(d5, xz) - t * 3.7;
		float a4 = amp * 0.16, a5 = amp * 0.09;
		h += a4 * sin(f4) + a5 * sin(f5);
		dh += d4 * k4 * a4 * cos(f4) + d5 * k5 * a5 * cos(f5);
		if (Q.x > 2.5) {
			float2 p = xz * 3.4 + t * 0.35;
			h += (fbm2(p) - 0.5) * amp * 0.55;
			float e = 0.08;
			dh += float2(fbm2(p + float2(e, 0)) - fbm2(p), fbm2(p + float2(0, e)) - fbm2(p)) * amp * 5.0;
		}
	}
}

// amt: 頂点αの根元からの重み + Extra.w。Extra.w は岩まで滑らせないよう除く。
// そよ風は常時、強風と暴風と上下は C++ の TacAir と同じ位相。
float3 Sway(float3 w, float amt)
{
	float vert = amt - Extra.w;
	if (vert < 0) vert = 0;
	float bend = saturate(vert) + saturate(vert - 1.0) * 0.22;
	if (bend <= 0.001) return w;
	float2 m = AirMain();
	float2 b = AirBreeze();
	float lift = AirLift();
	float g = saturate(length(m) / 2.70);
	float t = Eye.w;
	float s = sin(t * 1.7 + w.x * 0.9 + w.z * 0.7) * 0.55 + sin(t * 2.9 + w.x * 1.7) * 0.28;
	float rain = RainFilm();
	if (rain > 0.5) { bend *= 1.45; g = saturate(g + 0.35); }
	float flick = bend * (0.06 + g * 0.18) * (1.0 + rain * 0.85);
	w.x += s * flick + b.x * bend * 0.38 + m.x * bend * 0.26;
	w.z += cos(t * 1.3 + w.z * 1.1 + w.x * 0.3) * flick * 0.85 + b.y * bend * 0.32 + m.y * bend * 0.22;
	w.y += lift * bend * 0.16;
	if (rain > 0.5) w.y -= bend * 0.045 * sin(t * 2.2 + w.x);
	return w;
}

float GustGone(float3 w)
{
	float2 p = w.xz;
	float2 h0 = AirHide0.xy, h1 = AirHide0.zw, h2 = AirHide1.xy, h3 = AirHide1.zw;
	if (h0.x < 900.0 && dot(p - h0, p - h0) < 0.36) return 1;
	if (h1.x < 900.0 && dot(p - h1, p - h1) < 0.36) return 1;
	if (h2.x < 900.0 && dot(p - h2, p - h2) < 0.36) return 1;
	if (h3.x < 900.0 && dot(p - h3, p - h3) < 0.36) return 1;
	return 0;
}

// 足は残し、頭の高さだけ同じ風で倒す。量は頭蓋も髪の頭もこの式だけ。
float3 WindLean(float localY)
{
	float h = saturate(localY / 1.55);
	h = h * h;
	float3 o = 0;
	if (h <= 0.001) return o;
	// 視点が 4m を超えると倒れを 1.55 まで増していた。背中の頂点だけ動き、骨に付いた翼の根元が外れて羽が扇になる。
	// 近いときに付いて見えていた倒れのまま、どの距離でも同じにする。
	float reach = 0.42;
	float2 m = AirMain();
	float2 b = AirBreeze();
	float lift = AirLift();
	float k = h * reach;
	float flutter = sin(Eye.w * 1.6 + localY * 2.2) * (0.02 + length(m) * 0.025);
	o.x = (b.x * 0.22 + m.x * 0.11) * k + flutter * k;
	o.z = (b.y * 0.18 + m.y * 0.10) * k;
	o.y = lift * 0.08 * k;
	return o;
}

// 舞台の人・敵・武具。sway=1 の描画だけ。mode 7 の髪はここを通らない。
void BodyWind(inout float3 w, float localY)
{
	if (Extra.w < 0.75) return;
	if (OutlineColor.a < 1.5) return;
	if (Params.y > 0.5) return;
	w += WindLean(localY);
}

PSIn ShadeStatic(VSIn v, row_major float4x4 WM)
{
	PSIn o;
	float3 w = mul(float4(v.p, 1), WM).xyz;
	float3 n = normalize(mul(v.n, (float3x3)WM));
	// 移動マス・範囲・カーソルは頂点αが半透明。Sway は (1-α) を草の重みにするので、そのままだとマスが風で倒れる。
	// DrawOverlayQuads が Extra.x < 0 を入れる。水面の頂点変位（mode 1）もマスには掛けない。
	if (Extra.x > -0.5) {
	w = Sway(w, (1. - v.c.a) * 4. + Extra.w);
	BodyWind(w, v.p.y);
	// 髪は mode 7 なので上の BodyWind に入らない。頭蓋の頂点だけ倒れると、髪の頭が骨に残って禿げる。
	// 体は頂点を縮尺済み、髪はワールド側で縮尺する。高さを揃えてから、同じ倒れを足す。
	if (Params.y > 6.5 && Params.y < 7.5 && Extra.w >= 0.75)
		w += WindLean(v.p.y * length(WM[1].xyz));
	// 体は noTess で OutlineColor.a=2。滝の mode が定数に残っても、人や敵の頂点は流さない。
	if (OutlineColor.a < 1.5 && Params.y > 0.5 && Params.y < 1.5) {
		if (n.y > 0.45) {
			float t = Eye.w;
			float th = FogColor.a;
			float amp = WaveAmp(th);
			float2 flow = v.c.rg * 2.0 - 1.0;
			float rush = saturate(v.c.b * 1.35);
			float spd = lerp(0.45, 2.6, rush);
			float h;
			float2 dh;
			WaterWave(w.xz - flow * t * spd, t, amp * (1.0 + rush * 0.85), h, dh);
			w.y += h;
			float2 rdh;
			w.y += RippleH(w.xz, t, rdh);
			w += float3(-dh.x, 0, -dh.y) * 0.04;
		} else {
			// 長い滝は上端だけ風でずらすと、下へ続く柱が途中から折れて見える。
			// 風は柱ごと、さざめきは面の向きだけ。高さでは横に動かさない。
			float2 dir = AirMain() + AirBreeze();
			float dl = length(dir);
			if (dl > 1e-4) dir /= dl;
			float g = saturate(length(AirMain()) / 2.70);
			float br = saturate(length(AirBreeze()) / 0.40);
			float sway = g * 0.16 + br * 0.05;
			w.x += dir.x * sway;
			w.z += dir.y * sway;
			float ripple = sin(w.y * 1.65 - Eye.w * 3.4);
			w += n * ripple * (0.018 + g * 0.04);
		}
	} else if (OutlineColor.a < 1.5 && Params.y > 1.5 && Params.y < 2.5) {
		if (n.y > 0.45) {
			float t = Eye.w;
			float2 flow = v.c.rg * 2.0 - 1.0;
			w.y += sin(dot(w.xz, flow) * 1.6 - t * 0.9) * (0.028 + GustAmt() * 0.02);
			float2 rdh;
			w.y += RippleH(w.xz, t, rdh) * 0.7;
		} else {
			w = FallLean(w, n, 0.16);
			w.x += sin(w.y * 0.45 - Eye.w * 0.32 + w.z * 0.2) * 0.11;
			w.z += cos(w.y * 0.38 - Eye.w * 0.28) * 0.07;
			w.y -= 0.04 * sin(Eye.w * 0.4 + w.x);
		}
	}
	}
	w += n * Params.x;
	float wmS = clamp(length(WM[1].xyz), 0.2, 4.0);
	o.w = w; o.n = n; o.uv = v.uv; o.c = v.c;
	o.mapxz = (OutlineColor.a > 1.5 || (Params.y > 6.5 && Params.y < 7.5))
		? float3(v.p.x * wmS, v.p.z * wmS, v.p.y * wmS)
		: float3(v.p.x, v.p.z, v.p.y);
	o.pos = mul(float4(w, 1), VP);
	return o;
}
PSIn VSS(VSIn v) { return ShadeStatic(v, World); }
PSIn VSSB(VSIn v, float4 r0 : TEXCOORD4, float4 r1 : TEXCOORD5, float4 r2 : TEXCOORD6, float4 r3 : TEXCOORD7)
{
	row_major float4x4 WM = float4x4(r0, r1, r2, r3);
	return ShadeStatic(v, WM);
}
float4 ShadowPos(float3 p, float3 n, float a, float localY)
{
	float3 w = p;
	w = Sway(w, (1. - a) * 4. + Extra.w);
	BodyWind(w, localY);
	w += n * Params.x;
	return mul(float4(w, 1), VP);
}
float4 VSSSh(VSIn v) : SV_Position
{
	float3 n = normalize(mul(v.n, (float3x3)World));
	return ShadowPos(mul(float4(v.p, 1), World).xyz, n, v.c.a, v.p.y);
}
float4 VSSBSh(VSIn v, float4 r0 : TEXCOORD4, float4 r1 : TEXCOORD5, float4 r2 : TEXCOORD6, float4 r3 : TEXCOORD7) : SV_Position
{
	row_major float4x4 WM = float4x4(r0, r1, r2, r3);
	float3 n = normalize(mul(v.n, (float3x3)WM));
	return ShadowPos(mul(float4(v.p, 1), WM).xyz, n, v.c.a, v.p.y);
}
float4 VSKSh(VKIn v) : SV_Position
{
	float4x4 m = Bones[v.bi.x] * v.bw.x + Bones[v.bi.y] * v.bw.y + Bones[v.bi.z] * v.bw.z + Bones[v.bi.w] * v.bw.w;
	float3 lp = mul(float4(v.p, 1), m).xyz;
	float3 w = mul(float4(lp, 1), World).xyz;
	BodyWind(w, v.p.y);
	return mul(float4(w, 1), VP);
}

PSIn VSK(VKIn v)
{
	float4x4 m = Bones[v.bi.x] * v.bw.x + Bones[v.bi.y] * v.bw.y + Bones[v.bi.z] * v.bw.z + Bones[v.bi.w] * v.bw.w;
	float3 lp = mul(float4(v.p, 1), m).xyz;
	float3 ln = mul(v.n, (float3x3)m);
	PSIn o;
	float3 w = mul(float4(lp, 1), World).xyz;
	float3 n = normalize(mul(ln, (float3x3)World));
	BodyWind(w, v.p.y);
	w += n * Params.x;
	o.w = w; o.n = n; o.uv = v.uv; o.c = float4(1, 1, 1, 1); o.mapxz = float3(lp.x, lp.z, lp.y);
	o.pos = mul(float4(w, 1), VP);
	return o;
}

// 影の芯を 0 にすると全マップで床も体も黒く潰れる。日向よりはっきり暗く、模様は残す。
float ShadowVis(float s)
{
	return lerp(0.46, 1.0, pow(saturate(s), 1.35));
}

float ShadowAt(float3 w, float3 n)
{
	[branch] if (LightDir.w < 0.5) return 1;
	float3 l = normalize(LightDir.xyz);
	float ndl = saturate(dot(n, l));
	w += n * (0.03 + (1. - ndl) * 0.05);
	float4 sp = mul(float4(w, 1), LightVP);
	float2 uv = sp.xy / sp.w * float2(.5, -.5) + .5;
	float z = sp.z / sp.w - 0.0015;
	[branch] if (any(uv < 0) || any(uv > 1) || z >= 1) return 1;
	// 反射パスは半解像度・水面の揺らぎ越し。4点比較で影の輪郭と濃さをそのまま保つ。
	[branch] if (ReflectInfo.z > 0.5) {
		float tr = Fog.w * 3.5;
		float sr = ShadowMap.SampleCmpLevelZero(SC, uv + float2(tr, tr), z);
		sr += ShadowMap.SampleCmpLevelZero(SC, uv + float2(-tr, tr), z);
		sr += ShadowMap.SampleCmpLevelZero(SC, uv + float2(tr, -tr), z);
		sr += ShadowMap.SampleCmpLevelZero(SC, uv + float2(-tr, -tr), z);
		return ShadowVis(sr * 0.25);
	}
	// 単位円盤。地面の位置で回して、模様がカメラに追従して流れないようにする。
	const float2 k[16] = {
		float2(-0.326212, -0.405810), float2(-0.840144, -0.073580), float2(-0.695914, 0.457137),
		float2(-0.203345, 0.620716), float2(0.962340, -0.194983), float2(0.473434, -0.480026),
		float2(0.519456, 0.767022), float2(0.185461, -0.893124), float2(0.507431, 0.064425),
		float2(0.896420, 0.412458), float2(-0.321940, -0.932615), float2(-0.791559, -0.597710),
		float2(0.089842, 0.323164), float2(-0.461230, 0.218612), float2(0.248110, 0.553812),
		float2(-0.118392, -0.210418)
	};
	// 超軽量は1点。軽量と標準は円盤の大きさだけ広げ、枚数は変えない。
	[branch] if (Q.x < 1.5 || (Q.x > 3.5 && Q.x < 4.5)) {
		if (Q.x > 3.5 && Q.x < 4.5) return ShadowVis(ShadowMap.SampleCmpLevelZero(SC, uv, z));
		float ang = frac(dot(w.xz, float2(0.1031, 0.11369))) * 6.2831853;
		float cs, sn;
		sincos(ang, sn, cs);
		float t0 = Fog.w * (Q.x > 0.5 ? 7.6 : 5.0);
		float s0 = 0;
		[loop] for (int i = 0; i < 12; i++) {
			float2 o = k[i];
			float2 r = float2(o.x * cs - o.y * sn, o.x * sn + o.y * cs);
			s0 += ShadowMap.SampleCmpLevelZero(SC, uv + r * t0, z);
		}
		return ShadowVis(s0 * (1.0 / 12.0));
	}
	// 自然光。足元は細く、遮蔽が遠いほど太陽の視半径ぶん縁が広がる。
	// 広がりは探索円の内側まで。影の中は探索だけで打ち切るので、外側の追加サンプルは足さない。
	int nb = (Q.x > 2.5) ? 8 : 4;
	float searchTex = (Q.x > 2.5) ? 8.0 : 5.0;
	float search = Fog.w * searchTex;
	float avg = 0;
	float cnt = 0;
	[loop] for (int b = 0; b < nb; b++) {
		float d = ShadowMap.SampleLevel(SL, uv + k[b] * search, 0).r;
		if (d > 0.001 && d < z) { avg += d; cnt += 1; }
	}
	[branch] if (cnt < 0.5) return 1;
	// 近い遮蔽は細いまま。遠いほど縁だけ大きく広げる。
	float pen = saturate((z - avg / cnt) * ((Q.x > 5.5) ? 7.5 : 5.5));
	float contact = (Q.x > 5.5) ? 1.55 : ((Q.x > 2.5) ? 1.25 : 1.05);
	float sun = (Q.x > 5.5) ? 20.0 : ((Q.x > 2.5) ? 13.0 : 8.0);
	float radTex = lerp(contact, sun, pen);
	float capTex = searchTex * 0.92;
	if (radTex > capTex) radTex = capTex;
	[branch] if (cnt >= (float)nb - 0.5) return ShadowVis(0);
	float ang = frac(dot(w.xz, float2(0.1031, 0.11369))) * 6.2831853;
	float cs, sn;
	sincos(ang, sn, cs);
	float t = Fog.w * radTex;
	float zb = z - t * 0.2;
	int taps = 12;
	float s = 0;
	[loop] for (int i = 0; i < taps; i++) {
		float2 o = k[i];
		float2 r = float2(o.x * cs - o.y * sn, o.x * sn + o.y * cs);
		s += ShadowMap.SampleCmpLevelZero(SC, uv + r * t, zb);
	}
	// 芯は日向の半分弱。縁のぼかしだけ、サンプルの混ざりを残す。
	return ShadowVis(s / taps);
}

float3 HueRotate(float3 c, float a)
{
	const float3 k = float3(0.57735, 0.57735, 0.57735);
	float ca = cos(a);
	return c * ca + cross(k, c) * sin(a) + k * dot(k, c) * (1. - ca);
}

float SkinMask(float3 c)
{
	float mx = max(c.r, max(c.g, c.b)), mn = min(c.r, min(c.g, c.b));
	float sat = (mx - mn) / max(mx, 1e-3);
	float warm = step(c.b, c.g) * step(c.g, c.r);
	return warm * smoothstep(0.5, 0.62, mx) * (1. - smoothstep(0.38, 0.55, sat)) * smoothstep(0.12, 0.2, sat);
}

// 標準で薄く、限界突破まで段々。超軽量と軽量は無し。テッセレーションは使わない。
float DewAmt()
{
	// 無印の各段の量は従来どおり。世界の濡れは限界突破で止める。上の段は地形へ回す。
	return QLerp(QRank(), 0.0, 0.0, 0.22, 0.42, 0.64, 0.84, 1.0, 1.0);
}

float3 DewShade(float3 col, float3 albedo, float3 n, float3 v, float sh, float flesh, float hair)
{
	float dew = DewAmt();
	[branch] if (dew < 0.001) return col;
	float mx = max(albedo.r, max(albedo.g, albedo.b));
	float mn = min(albedo.r, min(albedo.g, albedo.b));
	float sat = (mx - mn) / max(mx, 1e-3);
	float gray = 1. - smoothstep(0.04, 0.16, sat);
	float hide = smoothstep(0.07, 0.22, mx) * (1. - smoothstep(0.9, 0.98, mx)) * (1. - gray * 0.82);
	float body = max(flesh, hide * 0.7);
	float coat = max(body, hair);
	[branch] if (coat < 0.02) return col;
	float3 l = normalize(LightDir.xyz);
	float3 h = normalize(l + v);
	float ndl = saturate(dot(n, l));
	float ndv = saturate(dot(n, v));
	float ndh = saturate(dot(n, h));
	float wrap = saturate(dot(n, l) * 0.5 + 0.5);
	float3 sub = lerp(albedo, albedo * float3(1.18, 0.52, 0.4), flesh);
	col += sub * wrap * dew * coat * 0.18 * sh;
	[branch] if (hair > 0.5) {
		float3 up = abs(n.y) > 0.92 ? float3(1, 0, 0) : float3(0, 1, 0);
		float3 tng = normalize(cross(up, n));
		float ah = dot(tng, h);
		float spec = pow(saturate(sqrt(saturate(1. - ah * ah)) * ndh), lerp(28., 96., dew));
		col += float3(1, 0.98, 0.94) * spec * ndl * dew * 0.62;
		col += albedo * pow(1. - ndv, 3.) * dew * 0.28;
		[branch] if (Q.x > 4.5 && ReflectInfo.z < 0.5) {
			float pore = fbm2(albedo.rg * 18.0 + n.xz * 9.0);
			col += float3(1, 0.96, 0.9) * pow(ndh, 90.) * ndl * dew * pore * 0.18;
		}
	} else {
		float spec = pow(ndh, lerp(16., 72., dew)) * ndl;
		float wet = pow(1. - ndv, lerp(3.6, 2.1, dew));
		col += float3(1, 0.97, 0.92) * spec * dew * coat * 0.24;
		col += lerp(albedo, float3(1, 0.95, 0.9), 0.3) * wet * dew * coat * 0.2;
		[branch] if (Q.x > 2.5 && flesh > 0.4) {
			float pore = (ReflectInfo.z > 0.5) ? 0.5 : fbm2(albedo.rb * 22.0 + n.xy * 11.0);
			col += lerp(albedo, float3(1, 0.55, 0.42), 0.35) * wrap * dew * flesh * (0.06 + pore * 0.08);
			col += float3(1, 0.97, 0.94) * pow(ndh, lerp(48., 110., dew)) * ndl * dew * flesh * 0.12;
		}
	}
	return col;
}

// ボロノイの最近点と、次点との差（溝の幅）。
float2 VoronoiGap(float2 p)
{
	float2 cell = floor(p);
	float2 f = frac(p);
	float d1 = 8, d2 = 8;
	[unroll] for (int j = -1; j <= 1; ++j)
	[unroll] for (int i = -1; i <= 1; ++i) {
		float2 g = float2(i, j);
		float2 o = hash22(cell + g);
		float d = length(g + o - f);
		if (d < d1) { d2 = d1; d1 = d; }
		else if (d < d2) d2 = d;
	}
	return float2(d1, d2 - d1);
}

float Aniso(float3 t, float3 h, float ndh, float power)
{
	float td = dot(t, h);
	return pow(saturate(sqrt(saturate(1 - td * td)) * ndh), power);
}

float3 Bump(float3 nGeo, float3 tn)
{
	tn = tn * 2 - 1;
	tn.y = -tn.y;
	float3 ref = abs(nGeo.y) < 0.98 ? float3(0, 1, 0) : float3(1, 0, 0);
	float3 T = normalize(cross(ref, nGeo));
	float3 B = cross(nGeo, T);
	return normalize(T * tn.x + B * tn.y + nGeo * tn.z);
}

float3 Tri(Texture2DArray tex, float slice, float3 p, float3 n, float scale)
{
	float3 w = abs(n);
	w /= max(w.x + w.y + w.z, 1e-3);
	float3 x = tex.Sample(SL, float3(p.zy * scale, slice)).rgb;
	float3 y = tex.Sample(SL, float3(p.xz * scale, slice)).rgb;
	float3 z = tex.Sample(SL, float3(p.xy * scale, slice)).rgb;
	return x * w.x + y * w.y + z * w.z;
}

float3 SphereLookupEarly(float3 r)
{
	float m = 2.0 * sqrt(max(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0), 1e-5));
	return SphereMap.SampleLevel(CL, r.xy / m + 0.5, 0).rgb;
}

float3 SunTint()
{
	float hr = Wx.y;
	float wx = Wx.x;
	float th = FogColor.a;
	float3 s = float3(1.02, 0.97, 0.90);
	if (hr > 0.5 && hr < 1.5) s = float3(1.16, 0.78, 0.54);
	else if (hr >= 1.5 && hr < 2.5) s = float3(1.06, 0.96, 0.84);
	else if (hr >= 2.5 && hr < 3.5) s = float3(1.22, 0.64, 0.38);
	else if (hr >= 3.5 && hr < 5.5) s = float3(0.62, 0.74, 1.04);
	else if (hr >= 5.5 && hr < 6.5) s = float3(1.08, 0.58, 0.46);
	else if (hr >= 6.5 && hr < 7.5) s = float3(0.96, 0.82, 1.08);
	else if (hr >= 7.5 && hr < 8.5) s = float3(0.68, 0.78, 1.06);
	else if (hr >= 8.5) s = float3(0.76, 0.84, 1.08);
	if (wx > 0.5 && wx < 1.5) s *= float3(0.84, 0.90, 0.98);
	else if (wx > 1.5 && wx < 2.5) s *= float3(0.90, 0.95, 1.04);
	else if (wx > 2.5 && wx < 3.5) s *= float3(0.98, 0.80, 0.68);
	else if (wx > 3.5 && wx < 4.5) s *= float3(0.86, 0.89, 0.92);
	else if (wx > 4.5 && wx < 5.5) s *= float3(0.72, 0.80, 0.96);
	else if (wx > 5.5 && wx < 6.5) s *= float3(1.06, 0.90, 0.68);
	else if (wx > 8.5) s *= float3(1.10, 0.98, 0.84);
	if (th > 4.5 && th < 5.5) s = lerp(s, float3(1.15, 0.66, 0.42), 0.35);
	else if (th > 7.5 && th < 8.5) s = lerp(s, float3(0.56, 0.90, 1.08), 0.42);
	else if (th > 11.5 && th < 12.5) s = lerp(s, float3(0.94, 0.82, 1.12), 0.30);
	else if (th > 13.5 && th < 14.5) s = lerp(s, float3(0.92, 0.98, 1.12), 0.32);
	else if (th > 14.5 && th < 15.5) s = lerp(s, float3(1.16, 1.02, 0.74), 0.36);
	else if (th > 15.5) s = lerp(s, float3(1.10, 0.92, 1.02), 0.28);
	float tempK = clamp((AirL.w - 18.0) / 26.0, -1.0, 1.0);
	s *= lerp(float3(0.94, 0.98, 1.06), float3(1.06, 0.98, 0.91), tempK * 0.5 + 0.5);
	return s;
}

float3 LitCore(float3 albedo, float3 n, float3 v, float rough, float3 f0, float sh, float skin)
{
	float3 l = normalize(LightDir.xyz);
	float nd = dot(n, l);
	// 背を向けた面も 0 にしない。向きは試合で変わるので、陰でも服と顔が読める明るさにする。
	float soft = lerp(saturate(nd), saturate((nd + 0.44) / 1.44), skin);
	float ndl = lerp(0.38, 1.0, soft);
	float3 h = normalize(l + v);
	float ndh = saturate(dot(n, h));
	float ndv = saturate(dot(n, v));
	float a = max(rough, 0.045);
	a *= a;
	float a2 = a * a;
	float den = ndh * ndh * (a2 - 1.) + 1.;
	float D = a2 / max(3.14159 * den * den, 1e-4);
	// Smith-GGX 可視性項
	float kG = a * 0.5;
	float gV = ndv / max(ndv * (1.0 - kG) + kG, 1e-4);
	float gL = saturate(nd) / max(saturate(nd) * (1.0 - kG) + kG, 1e-4);
	float Vis = gV * gL;
	float3 F = f0 + (1. - f0) * pow(1. - saturate(dot(h, v)), 5.);
	float3 amb = lerp(GndAmb.rgb, SkyAmb.rgb, saturate(n.y * .5 + .5)) * SkyAmb.w;
	// 接地・下向きの照り返し（地面反射バウンス）
	float gBounce = saturate(-n.y * 0.65 + 0.35) * (0.4 + 0.6 * sh);
	amb += GndAmb.rgb * gBounce * 0.14;
	float3 sun = SunTint();
	float3 diff = albedo * (amb + sun * ndl * sh) * (1. - f0);
	float3 spec = sun * D * Vis * F * ndl * sh * 0.16;
	// 皮膚サブサーフェス散乱（影境界の暖かい赤み + 逆光透過 + 柔らかな耳/頬の回り込み）
	if (skin > 0.1) {
		float wrap = saturate((nd + 0.60) / 1.60);
		float sssBand = pow(saturate(1.0 - abs(nd) * 1.35), 1.55) * wrap;
		diff += albedo * float3(1.22, 0.44, 0.30) * sun * sssBand * skin * 0.22 * (0.42 + 0.58 * sh);
		float back = pow(saturate(dot(-l, v)), 2.8) * pow(1.0 - ndv, 1.5);
		diff += albedo * float3(1.28, 0.44, 0.28) * sun * back * skin * 0.28 * sh;
	}
	// IBL 環境スペキュラ反射（金属・濡れ面・装備・氷など）
	float3 rdir = reflect(-v, n);
	float3 Fenv = f0 + (max(1.0 - rough, f0) - f0) * pow(1.0 - ndv, 5.0);
	float3 envCol = (Q.x < 0.5) ? SphereLookupEarly(rdir) : EnvMap.SampleLevel(CL, rdir, saturate(rough) * 5.0).rgb;
	float envW = lerp(0.12, 0.34, saturate(1.0 - rough)) * (0.45 + 0.55 * sh);
	spec += envCol * Fenv * envW;
	// 稲妻の天空フラッシュ照り返し
	if (FxNow.z > 0.01) {
		diff += albedo * float3(0.72, 0.84, 1.0) * saturate(n.y * 0.55 + 0.45) * FxNow.z * 0.58;
	}
	diff += lerp(SkyAmb.rgb, sun, 0.25) * pow(1. - ndv, 4.5) * 0.09;
	return diff + spec;
}

float3 LitTiny(float3 albedo, float3 n, float3 v, float rough, float3 f0, float sh, float skin)
{
	float3 l = normalize(LightDir.xyz);
	float nd = dot(n, l);
	float ndl = lerp(0.38, 1.0, saturate(nd * 0.5 + 0.5));
	float3 amb = lerp(GndAmb.rgb, SkyAmb.rgb, saturate(n.y * .5 + .5)) * SkyAmb.w * 0.88;
	float3 sun = SunTint();
	float3 h = normalize(l + v);
	float ndh = saturate(dot(n, h));
	float ndv = saturate(dot(n, v));
	float sp = pow(ndh, lerp(16.0, 56.0, saturate(1.0 - rough))) * saturate(nd * 0.7 + 0.3) * sh;
	float3 F = f0 + (1.0 - f0) * pow(1.0 - ndv, 4.0);
	float3 c = albedo * (amb + sun * ndl * sh) * (1.0 - f0 * 0.5);
	c += sun * F * sp * lerp(0.24, 0.90, saturate(1.0 - rough));
	c += SphereLookupEarly(reflect(-v, n)) * F * lerp(0.08, 0.28, saturate(1.0 - rough)) * (0.5 + 0.5 * sh);
	if (skin > 0.1) {
		float sss = pow(saturate(1.0 - abs(nd) * 1.4), 1.6);
		c += albedo * float3(1.18, 0.45, 0.32) * sun * sss * skin * 0.15;
	}
	if (FxNow.z > 0.01) c += albedo * float3(0.72, 0.84, 1.0) * saturate(n.y * 0.55 + 0.45) * FxNow.z * 0.50;
	c += lerp(SkyAmb.rgb, sun, 0.22) * pow(1.0 - ndv, 3.6) * 0.10;
	return c;
}

float3 Lit(float3 albedo, float3 n, float3 v, float rough, float3 f0, float sh, float skin)
{
	[branch] if (Q.x > 3.5 && Q.x < 4.5) return LitTiny(albedo, n, v, rough, f0, sh, skin);
	float3 c = LitCore(albedo, n, v, rough, f0, sh, skin);
	[branch] if (Q.x < 1.5) {
		// 標準だけ、法線の折れに薄い接触陰。軽量にも軽い質感。
		// fwidth は四分の画素を揃える。使わない段では呼ばない。絵は同じ。
		if (Q.x > 0.5) {
			float g = length(fwidth(n));
			c *= lerp(1., saturate(1. - g * 2.0), 0.28);
		}
		return c;
	}
	float3 l = normalize(LightDir.xyz);
	float3 h = normalize(l + v);
	float ndl = saturate(dot(n, l));
	float ndh = saturate(dot(n, h));
	float sharp = (Q.x > 2.5) ? 56. : 32.;
	float gain = (Q.x > 2.5) ? 0.1 : 0.05;
	c += float3(1, 0.97, 0.9) * pow(ndh, sharp) * ndl * sh * gain;
	if (Q.x > 2.5) {
		float wrap = saturate(dot(n, l) * 0.5 + 0.5);
		c += albedo * SkyAmb.rgb * wrap * sh * 0.06;
		c += albedo * pow(saturate(dot(n, h)), 6.) * ndl * sh * 0.045;
	}
	if (Q.x > 4.5) {
		float pwr = (Q.x > 5.5) ? 88. : 64.;
		float gn = (Q.x > 5.5) ? 0.14 : 0.09;
		c += float3(1, 0.98, 0.92) * pow(ndh, pwr) * ndl * sh * gn;
		c += albedo * pow(saturate(1. - saturate(dot(n, v))), 4.) * (Q.x > 5.5 ? 0.06 : 0.035);
	}
	return c;
}

float SightAmt(float3 w)
{
	if (Sight.w < 0.5) return 0;
	float best = 1e4;
	[unroll] for (int i = 0; i < 16; i++) {
		float2 d = abs(w.xz - Ally[i].xy);
		float man = d.x + d.y;
		best = min(best, lerp(1e4, man, step(0.5, Ally[i].z)));
	}
	float r1 = max(Sight.x, 1);
	float r0 = r1 * 0.72;
	return smoothstep(r0, r1, best);
}

// カット中、味方・敵の足元まわりの物を透かす。床は残す。
float AllyGhost(float3 w)
{
	if (CamNear.z < 0.5) return 0;
	float g = 0;
	[unroll] for (int i = 0; i < 16; i++) {
		if (Ally[i].z < 0.5) continue;
		float d = length(w.xz - Ally[i].xy);
		g = max(g, saturate(1.85 - d * 0.95));
	}
	g *= saturate((w.y - 0.06) * 5.0);
	return g;
}

float HoleCover(float3 w, float ny, float3 focus, float r)
{
	if (w.y < focus.y + 0.32) return 0;
	float dist = length(w.xz - focus.xz);
	float fall = 1.0 - saturate(dist / max(r, 0.2));
	fall = fall * fall * (3.0 - 2.0 * fall);
	if (fall < 0.01) return 0;
	float dFrag = dot(w - Eye.xyz, CamFwd.xyz);
	float dFocus = dot(focus - Eye.xyz, CamFwd.xyz);
	float inFront = dFocus - dFrag;
	if (inFront < 0.10) return 0;
	float above = saturate((w.y - focus.y - 0.28) * 2.4);
	if (above < 0.2 && ny < 0.55) return 0;
	float v = fall * max(above, saturate(inFront * 1.2) * above);
	if (v > 0.28) return 1;
	return v;
}

float OpaqueLo() { return Hole2.x; }
float OpaqueHi()
{
	float hi = CamNear.w;
	float lo = Hole2.x;
	return hi >= lo ? hi : (lo + 0.55);
}

// カーソル／キャラの層＋移動帯は残す。上の階だけ透かす。下の階は残す。
float OtherLayer(float3 w, float ny)
{
	if (max(Hole2.y, Wx.w) < 0.5) return 0;
	float yHi = OpaqueHi();
	float rad = Hole2.w > 1.0 ? Hole2.w : 18.0;
	float xz = length(w.xz - Hole0.xz);
	if (Hole1.w > 0.5) xz = min(xz, length(w.xz - Hole1.xz));
	if (xz >= rad) return 0;
	// 上の階だけ透かす。下の階は見えていても邪魔にならないので残す。
	if (w.y > yHi + 0.04) return 1;
	return 0;
}

// 同一帯の床は残す。別層が画面上で焦点を隠すときだけ層として透かす。
float ViewOccludeAt(float3 w, float ny, float4 spos, float3 focus)
{
	float yLo = OpaqueLo();
	float yHi = OpaqueHi();
	if (w.y >= yLo - 0.06 && w.y <= yHi + 0.06) return 0;
	if (w.y < yLo - 0.06) return 0;
	float dFrag = dot(w - Eye.xyz, CamFwd.xyz);
	float dFocus = dot(focus - Eye.xyz, CamFwd.xyz);
	if (dFocus - dFrag < 0.06) return 0;
	float4 cf = mul(float4(focus, 1), VP);
	if (cf.w < 0.05) return 0;
	float2 nf = cf.xy / cf.w;
	float2 nw;
	if (abs(spos.w) > 0.05) nw = spos.xy / spos.w;
	else {
		float4 cw = mul(float4(w, 1), VP);
		if (cw.w < 0.05) return 0;
		nw = cw.xy / cw.w;
	}
	float2 dlt = nw - nf;
	dlt.x *= Screen.x / max(Screen.y, 1);
	if (length(dlt) > 0.72) return 0;
	return 1;
}

float ViewOcclude(float3 w, float ny, float4 spos)
{
	if (max(Hole2.y, Wx.w) < 0.5) return 0;
	float g = ViewOccludeAt(w, ny, spos, Hole0.xyz);
	if (Hole1.w > 0.5) g = max(g, ViewOccludeAt(w, ny, spos, Hole1.xyz));
	return g;
}

static float sGhost = 0;

float TerrainGhost(float3 w, float ny, float4 spos)
{
	// ReflectInfo.x は本描画で「反射をサンプルする」フラグ。ここを見ると水面マップで透かしが死ぬ。
	if (ReflectInfo.z > 0.5) return 0;
	float g = 0;
	float r = Hole0.w;
	float yLo = OpaqueLo();
	float yHi = OpaqueHi();
	bool sameBand = (w.y >= yLo - 0.06 && w.y <= yHi + 0.06);
	if (r > 0.2 && !sameBand) {
		g = max(g, HoleCover(w, ny, Hole0.xyz, r));
		if (Hole1.w > 0.5) g = max(g, HoleCover(w, ny, Hole1.xyz, r));
	}
	g = max(g, OtherLayer(w, ny));
	g = max(g, ViewOcclude(w, ny, spos));
	if (CamNear.y > CamNear.x + 0.001) {
		float d = dot(w - Eye.xyz, CamFwd.xyz);
		if (d < CamNear.y)
			g = max(g, saturate((CamNear.y - d) / max(0.22, CamNear.y - CamNear.x)));
	}
	float ag = AllyGhost(w);
	if (ny > 0.62) ag *= saturate((w.y - 0.18) * 6.0);
	if (ag > 0.4) g = max(g, saturate((ag - 0.22) * 1.5));
	return saturate(g);
}

// 水面も同一帯は残す。別高さの水だけ層ごと透かす（足元だけの残しはしない）。
float LiquidAway(float3 w)
{
	if (ReflectInfo.z > 0.5) return 0;
	if (max(Hole2.y, Wx.w) < 0.5) return 0;
	float yHi = OpaqueHi();
	float rad = Hole2.w > 1.0 ? Hole2.w : 18.0;
	float xz = length(w.xz - Hole0.xz);
	if (Hole1.w > 0.5) xz = min(xz, length(w.xz - Hole1.xz));
	if (xz >= rad) return 0;
	if (w.y > yHi + 0.04) return 1;
	return 0;
}

float LiquidGhost(float3 w, float ny, float4 spos)
{
	if (ReflectInfo.z > 0.5) return 0;
	// 下へ落ちる滝は、層が違うだけでは消さない。
	// キャラの周囲か、カメラの直前か、画面上で焦点を隠すときだけ透かす。
	[branch] if (ny < 0.45) {
		float g = ViewOcclude(w, ny, spos);
		float dxz = length(w.xz - Hole0.xz);
		if (Hole1.w > 0.5) dxz = min(dxz, length(w.xz - Hole1.xz));
		float y0 = min(Hole0.y, OpaqueLo());
		float y1 = max(Hole0.y + 2.2, OpaqueHi());
		if (dxz < 3.4 && w.y > y0 - 0.35 && w.y < y1 + 0.35) g = max(g, 1);
		if (CamNear.y > CamNear.x + 0.001) {
			float d = dot(w - Eye.xyz, CamFwd.xyz);
			if (d > 0.02 && d < CamNear.y)
				g = max(g, saturate((CamNear.y - d) / max(0.22, CamNear.y - CamNear.x)));
		}
		return saturate(g);
	}
	return saturate(max(TerrainGhost(w, ny, spos), LiquidAway(w)));
}

void ClipGhost(float4 spos)
{
	if (Hole2.z < 0.5) {
		if (sGhost > 0.35) clip(-1 - abs(spos.x) * 0);
	} else {
		if (sGhost < 0.05) clip(-1 - abs(spos.x) * 0);
	}
}

void BeginGhost(float4 spos, float3 w, float ny)
{
	sGhost = TerrainGhost(w, ny, spos);
	ClipGhost(spos);
}

void BeginLiquidGhost(float4 spos, float3 w, float ny)
{
	sGhost = LiquidGhost(w, ny, spos);
	ClipGhost(spos);
}

float GhostA(float a)
{
	if (Hole2.z < 0.5) return a;
	return a * lerp(0.38, 0.22, saturate(sGhost));
}

void SoftGhost(float4 spos, float3 w, float ny)
{
	sGhost = TerrainGhost(w, ny, spos);
}

float FadeA(float a)
{
	return a * lerp(1.0, 0.22, saturate(sGhost));
}

// きらめき・反射・コースティクスは α だけ落とすと白く残る。色も落とす。
float3 GhostCol(float3 col)
{
	float g = saturate(sGhost);
	if (g < 0.02) return col;
	if (Hole2.z > 0.5)
		return col * lerp(0.50, 0.16, g);
	return col * lerp(1.0, 0.28, g);
}

void CutGhost(float4 spos, float3 w, float ny)
{
	BeginGhost(spos, w, ny);
}

float3 FogAt(float3 col, float3 w)
{
	float3 toW = w - Eye.xyz;
	float d = length(toW);
	float3 rd = toW / max(d, 1e-4);
	float fg = saturate((d - Fog.x) / max(0.01, Fog.y - Fog.x));
	float hMist = saturate(-w.y * Fog.z);
	if (Wx.x > 3.5 && Wx.x < 4.5) hMist = saturate(hMist + saturate((1.8 - w.y) * 0.14) * 0.42);
	fg = saturate(fg + hMist);
	float3 sunC = SunTint();
	float mie = pow(saturate(dot(rd, normalize(LightDir.xyz))), 5.0);
	float3 fogC = FogColor.rgb + sunC * mie * (0.22 + 0.16 * saturate(1.0 - abs(rd.y) * 3.0));
	float coldT = saturate((4.0 - AirL.w) / 14.0);
	float hotT = saturate((AirL.w - 28.0) / 14.0);
	fogC = lerp(fogC, fogC * float3(0.90, 0.96, 1.08), coldT * 0.25);
	fogC = lerp(fogC, fogC * float3(1.08, 0.96, 0.84), hotT * 0.25);
	if (Flood.y > 0.5) {
		float wSub = saturate((Flood.x - w.y + 0.15) * 0.85);
		float camUnder = saturate(Flood.z);
		float uMask = max(wSub * 0.65, camUnder);
		if (uMask > 0.02) {
			float3 seaFog = lerp(float3(0.06, 0.26, 0.44), float3(0.14, 0.48, 0.68), saturate(rd.y * 0.5 + 0.5)) * (0.58 + 0.42 * SunTint());
			fogC = lerp(fogC, seaFog, uMask * 0.82);
			float uDist = smoothstep(14.0, 95.0, d) * uMask * 0.62;
			fg = saturate(max(fg, uDist));
		}
	}
	col = lerp(col, fogC, fg * fg * 0.88);
	float sh = SightAmt(w);
	float3 dim = lerp(FogColor.rgb, float3(0.05, 0.06, 0.09), 0.82);
	col = lerp(col, dim, sh * 0.84);
	return col;
}

float3 ApplyFloodSubmerge(float3 col, float3 w, float3 n, float3 v, float isUnit)
{
	if (Flood.y < 0.5) return col;
	float wlWave = sin(w.x * 3.8 + Eye.w * 2.4) * 0.028 + cos(w.z * 3.3 - Eye.w * 1.9) * 0.024;
	float surfY = Flood.x + wlWave;
	float wDepth = max(0.0, surfY - w.y);
	float men = exp(-pow((w.y - surfY) * 14.0, 2.0)) * saturate(1.15 - abs(n.y) * 0.55);
	col += float3(0.84, 0.95, 1.0) * men * (isUnit > 0.5 ? 0.46 : 0.38);
	float sub = saturate(wDepth * 1.25);
	if (sub > 0.01) {
		float3 L = normalize(LightDir.xyz);
		float2 cUV = w.xz * 0.82 - L.xz * (w.y * 0.36) + float2(Eye.w * 0.04, -Eye.w * 0.03);
		float caus = CausAt(cUV, Eye.w * 1.06) * exp(-wDepth * 0.085) * saturate(n.y * 0.68 + 0.36);
		float3 absorb = exp(-float3(0.24, 0.075, 0.022) * min(wDepth, 4.0));
		col *= lerp(float3(1.0, 1.0, 1.0), absorb, sub * (isUnit > 0.5 ? 0.54 : 0.76));
		col += float3(0.42, 0.86, 1.0) * SunTint() * caus * sub * (isUnit > 0.5 ? 0.30 : 0.44);
		if (isUnit > 0.5) {
			float fr = pow(1.0 - saturate(dot(n, v)), 2.0);
			col += float3(0.56, 0.88, 1.0) * fr * sub * 0.48;
		} else {
			col = lerp(col, col + float3(0.04, 0.16, 0.26), sub * 0.28);
		}
	}
	return col;
}

struct GOut { float4 c : SV_Target0; float z : SV_Target1; };
GOut Emit(float4 c, float3 w)
{
	GOut o;
	o.c = c;
	o.z = saturate(length(Eye.xyz - w) / max(Fog.y, 1.));
	return o;
}
GOut EmitZ(float4 c, float z) { GOut o; o.c = c; o.z = z; return o; }

// カメラ前方の地形は消さず、BeginGhost で半透明に残す。
void CamShell(float4 spos, float3 w)
{
	BeginGhost(spos, w, 0.0);
}

float3 DetailN(float3 n, float3 w)
{
	float s = 0.26;
	if (Q.x > 0.5 && Q.x < 1.5) s = 0.30;
	else if (Q.x > 1.5 && Q.x < 2.5) s = 0.42;
	else if (Q.x > 2.5 && Q.x < 3.5) s = 0.88;
	else if (Q.x > 4.5 && Q.x < 5.5) s = 1.18;
	else if (Q.x > 5.5) s = 1.55;
	float e = (Q.x > 5.5) ? 0.08 : 0.14;
	float2 p = w.xz * (s > 1.2 ? 7.4 : (s > 0.5 ? 5.2 : 3.2));
	float3 t = normalize(cross(abs(n.y) < 0.92 ? float3(0, 1, 0) : float3(1, 0, 0), n));
	float3 b = cross(n, t);
	[branch] if (Q.x < 1.5 || (Q.x > 3.5 && Q.x < 4.5)) {
		float h0 = vnoise(p);
		float hx = vnoise(p + float2(e, 0));
		float hz = vnoise(p + float2(0, e));
		return normalize(n + (t * (h0 - hx) + b * (h0 - hz)) * s);
	}
	float th = FogColor.a;
	bool ease = th < 0.5 || (th > 1.5 && th < 2.5) || (th > 6.5 && th < 7.5);
	bool slim = th > 9.5 && th < 12.5;
	float h0 = 0, hx = 0, hz = 0;
	[branch] if (slim) { h0 = fbmSky(p); hx = fbmSky(p + float2(e, 0)); hz = fbmSky(p + float2(0, e)); }
	else if (ease) { h0 = fbm3(p); hx = fbm3(p + float2(e, 0)); hz = fbm3(p + float2(0, e)); }
	else { h0 = fbm2(p); hx = fbm2(p + float2(e, 0)); hz = fbm2(p + float2(0, e)); }
	float3 nn = n + (t * (h0 - hx) + b * (h0 - hz)) * s;
	// 2段目は細かい法線。遠い画素や半解像度の反射では既にエイリアスするので、本描画の近い所だけ回す。段を上げても世界側は増やさない。
	float distN = distance(w, Eye.xyz);
	[branch] if (Q.x > 4.5 && !slim && ReflectInfo.z < 0.5 && distN < 36.0) {
		float2 q = p * (Q.x > 5.5 ? 2.7 : 1.8);
		float g0 = 0, gx = 0, gz = 0;
		if (ease) { g0 = fbm3(q); gx = fbm3(q + float2(e, 0)); gz = fbm3(q + float2(0, e)); }
		else { g0 = fbm2(q); gx = fbm2(q + float2(e, 0)); gz = fbm2(q + float2(0, e)); }
		nn += (t * (g0 - gx) + b * (g0 - gz)) * (Q.x > 5.5 ? 0.55 : 0.32);
	}
	return normalize(nn);
}

float RainAmt()
{
	float w = Wx.x;
	if (w > 0.5 && w < 1.5) return 1.0;
	if (w > 4.5 && w < 5.5) return 1.28;
	return 0.0;
}

// 昼の暑い地図、高温、または熱波。雨と雪では汗を残さない。
float HotAmt()
{
	float theme = FogColor.a;
	float hour = Wx.y;
	float day = 0.0;
	if (hour < 0.5) day = 1.0;
	else if (hour > 1.5 && hour < 2.5) day = 0.72;
	else if (hour > 2.5 && hour < 3.5) day = 0.28;
	float hot = saturate((AirL.w - 25.0) / 13.0);
	if (theme > 0.5 && theme < 1.5) hot = max(hot, 0.62 * day);
	else if (theme > 3.5 && theme < 4.5) hot = max(hot, day);
	else if (theme > 4.5 && theme < 5.5) hot = max(hot, max(0.78, day));
	if (Wx.x > 8.5 && Wx.x < 9.5) hot = max(hot, 0.92);
	if (Wx.x > 0.5 && Wx.x < 1.5) hot *= 0.12;
	if (Wx.x > 4.5 && Wx.x < 5.5) hot = 0.0;
	if (Wx.x > 1.5 && Wx.x < 2.5) hot = 0.0;
	if (Wx.x > 6.5 && Wx.x < 7.5) hot = 0.0;
	return saturate(hot);
}

float ColdAmt()
{
	float theme = FogColor.a;
	float wx = Wx.x;
	float cold = saturate((6.0 - AirL.w) / 12.0);
	if (theme > 2.5 && theme < 3.5) cold = max(cold, 0.75);
	if (wx > 1.5 && wx < 2.5) cold = max(cold, 0.72);
	if (wx > 6.5 && wx < 7.5) cold = max(cold, 0.65);
	if (theme > 4.5 && theme < 5.5) cold = 0.0;
	return saturate(cold);
}

// 2D 接平面上の疎な立体涙滴セル（規則格子にならず、表面張力で溜まって滑り落ちる雫と水跡・3Dメニスカス法線勾配を返す）
float WetTeardropPlane(float2 p, float2 flowD, float2 perpD, float t, float scaleU, float scaleV, float keepThr, float seedOff,
	out float2 grad2D, out float wakeOut)
{
	grad2D = 0;
	wakeOut = 0;
	float uRaw = dot(p, perpD) * scaleU;
	float vRaw = dot(p, flowD) * scaleV;
	// 風と表面の微細な蛇行（隣の筋と平行にならず自然に揺らぐ）
	float meander = (vnoise(float2(uRaw * 0.42 + seedOff, vRaw * 0.24 - t * 0.08)) - 0.5) * 0.68;
	float u = uRaw + meander;
	float colId = floor(u);
	float hCol = hash21(float2(colId, seedOff * 3.17));
	float spd = lerp(0.42, 1.18, hCol);
	float vShift = vRaw - t * spd;
	float rowId = floor(vShift);
	float2 rnd = hash22(float2(colId * 1.31 + seedOff, rowId * 1.73 - seedOff));
	if (rnd.x < keepThr) return 0.0;
	// 表面張力のスティック・スリップ（少し溜まってからスッと滑り落ちる）
	float ph = frac(t * spd * 0.55 + rnd.y * 3.7);
	float slip = smoothstep(0.18, 0.96, ph);
	float cU = 0.24 + 0.52 * rnd.y;
	float cV = 0.24 + 0.44 * slip;
	float du = frac(u) - cU;
	float dv = frac(vShift) - cV; // +dv が進行方向（下流側・水滴の丸い先端）、-dv が上流側の尾
	float rad = lerp(0.14, 0.25, frac(rnd.x * 9.13));
	// 上流側（dv < 0）には濡れた細い尾（水跡）を引く
	if (dv < 0.0) {
		float wakeLen = rad * 3.6;
		float wkY = saturate(1.0 + dv / max(wakeLen, 1e-3));
		wakeOut = exp(-abs(du) / max(rad * 0.42, 0.02)) * wkY * wkY * 0.85;
	}
	float tailK = (dv < 0.0) ? saturate(1.0 + dv / max(rad * 2.6, 1e-3)) : 1.0;
	float rU = max(rad * lerp(0.30, 1.0, tailK), 0.025);
	float rV = (dv >= 0.0) ? rad : (rad * 2.45);
	float qU = du / rU;
	float qV = dv / max(rV, 0.025);
	float r2 = qU * qU + qV * qV;
	if (r2 >= 1.0) return 0.0;
	// 涙滴の下端ほど表面張力でぷっくり膨らむ半球メニスカス
	float dome = sqrt(max(1.0 - r2, 0.0)) * lerp(0.45, 1.12, saturate(dv / max(rad, 0.02) * 0.5 + 0.65)) * tailK;
	float invDome = rsqrt(max(1.0 - r2, 0.06));
	float gU = -qU * invDome * tailK;
	float gV = -qV * invDome * ((dv >= 0.0) ? 1.15 : 0.42);
	grad2D = perpD * gU + flowD * gV;
	return dome;
}

// 雨粒が体・アバター衣装に着弾し、その点から毛細管現象で輪状に染み広がり＆重力で下へ濡れ筋を引く浸潤パッチ計算
float WetImpactPatch(float2 p, float2 flowD, float2 perpD, float t, float scale, float hitAmt, float soakAmt, float seedOff, out float splashRing)
{
	splashRing = 0.0;
	if (hitAmt < 0.01 && soakAmt < 0.01) return 0.0;
	float u = dot(p, perpD) * scale;
	float v = dot(p, flowD) * scale;
	float2 cell = floor(float2(u, v));
	float2 f = frac(float2(u, v));
	float bestPatch = 0.0;
	float bestRing = 0.0;
	// 近傍2x2セルを見て、着弾点から隣セルへ染み広がる濡れ斑が切れないようにする
	[unroll] for (int oy = -1; oy <= 0; oy++) {
		[unroll] for (int ox = -1; ox <= 0; ox++) {
			float2 cid = cell + float2(ox + 0.5, oy + 0.5);
			float2 rnd = hash22(cid * float2(1.27, 1.91) + seedOff);
			float activeNeed = saturate(1.0 - max(soakAmt * 1.35, hitAmt * 0.72));
			if (rnd.x < activeNeed * 0.88) continue;
			float2 center = float2(ox, oy) + 0.22 + 0.56 * rnd;
			float2 d = f - center;
			// 雨粒の着弾サイクル（新しい雨粒が次々当たり、そこから周囲と下流へ濡れが広がる）
			float cyc = frac(t * lerp(0.22, 0.48, rnd.y) + rnd.x * 5.13);
			float grow = smoothstep(0.0, 0.78, cyc);
			float baseR = lerp(0.16, 0.88, pow(saturate(soakAmt), 0.68)) * lerp(0.58, 1.15, grow);
			float downScale = (d.y > 0.0) ? lerp(1.35, 3.10, saturate(soakAmt * 0.85 + grow * 0.35)) : 1.0;
			float2 q = float2(d.x / max(baseR, 0.05), d.y / max(baseR * downScale, 0.05));
			float r2 = dot(q, q);
			float patch = saturate(1.0 - r2) * saturate(0.35 + soakAmt * 0.95 + hitAmt * 0.45);
			bestPatch = max(bestPatch, patch);
			// 着弾直後の新鮮な雨粒の透明水輪（まだ乾いている服や濡れた肌の上でポツポツ当たる実感を作る）
			if (hitAmt > 0.04 && cyc < 0.34) {
				float ringR = lerp(0.08, 0.34, cyc / 0.34);
				float dist = length(d);
				float rk = saturate(1.0 - abs(dist - ringR) * 14.0) * (1.0 - cyc / 0.34) * hitAmt;
				bestRing = max(bestRing, rk);
			}
		}
	}
	splashRing = bestRing;
	return bestPatch;
}

// キャラ・アバター専用の物理濡れ膜＆雨粒浸潤＆流下水滴・水筋ソルバ
// ・雨粒の着弾点から体・衣装がじわじわ濡れ広がり（WetSim.xyz）、最終的に全身浸潤＆裾の保水へ至る
// ・重力＋風圧＋スカート裾や身体の揺れ方向へ接平面投影し、上から下＋風下/揺れ側へ透明な水筋と雫を流す
void EvalCharRainPhys(float3 w, float3 localP, float3 n, float wetEnv, float rainActive, float skin, float hair, float matKind,
	out float wetFilm, out float clothSoak, out float dropDome, out float rivMask, out float splashRingOut, out float3 nWater, out float3 flowWorld)
{
	splashRingOut = 0.0;
	float3 rootW = World[3].xyz;
	float wScale = max(length(World[1].xyz), 0.15);
	float invScale = rcp(wScale);
	float3 axR = World[0].xyz * invScale;
	float3 axU = World[1].xyz * invScale;
	float3 axF = World[2].xyz * invScale;
	float localY = saturate(localP.y / 1.62);
	float isCloth = (hair < 0.5 && skin < 0.25 && matKind >= -0.05) ? 1.0 : 0.0;
	float isSkirtZone = isCloth * smoothstep(0.62, 0.22, localY);

	// C++ 側の個体別濡れシミュレーション値（WetSim.w > 0.01 の Actor は 0 から時間積分された物理値を使用）
	bool hasActorSim = (WetSim.w > 0.01);
	float simHit = hasActorSim ? saturate(WetSim.x) : saturate(rainActive);
	float simSoak = hasActorSim ? saturate(WetSim.y) : saturate(wetEnv);
	float simHem = hasActorSim ? saturate(WetSim.z) : saturate(wetEnv * 0.85);
	float dryTop = hasActorSim ? saturate(ClimSimB.z) : 0.0;
	float actorSeed = WetSim.w * 37.0;

	// 世界風＋個体・部位ごとにばらつく気流渦＋スカート裾・衣装の揺れ
	float2 wGlob = AirMain() + AirBreeze();
	float stormBoost = saturate(rainActive - 0.85);
	float gust = GustAmt();
	float2 eddyXZ = CurlSky(rootW.xz * 0.31 + localP.xy * 0.72 + float2(Eye.w * 0.24, -Eye.w * 0.19));
	float eddySide = (vnoise(rootW.xz * 0.65 + localP.zy * 1.15 + Eye.w * 0.35) - 0.5);
	float3 localWind = float3(
		wGlob.x * (1.0 + stormBoost * 0.55) + eddyXZ.x * (1.35 + gust * 1.6),
		AirLift() * 0.35 + eddySide * 0.45,
		wGlob.y * (1.0 + stormBoost * 0.55) + eddyXZ.y * (1.35 + gust * 1.6));

	// スカート裾や袖・身体の風揺れ加速度（風向と揺れ位相で裾側へ引っ張られる）
	float swayOsc = sin(Eye.w * 3.4 + rootW.x * 1.7 + rootW.z * 1.3 + localP.x * 2.2) * (0.55 + gust * 0.75);
	float3 swayForce = float3(
		wGlob.x * 1.25 + eddyXZ.y * swayOsc * 1.8,
		0.0,
		wGlob.y * 1.25 - eddyXZ.x * swayOsc * 1.8) * (0.28 + isSkirtZone * 1.35 + hair * 0.65);

	// 斜めから吹き付ける雨の入射ベクトル（風上と上面ほど直接雨粒を受ける）
	float3 rainFrom = normalize(float3(-localWind.x * 1.25, lerp(6.8, 9.4, stormBoost), -localWind.z * 1.25));
	float windwardHit = saturate(dot(n, rainFrom) * 0.78 + 0.34);
	float topHit = saturate(n.y * 0.58 + 0.42);
	float expose = saturate(windwardHit * 0.68 + topHit * 0.46);

	// 重力＋局所風圧＋スカート・身体の揺れを表面接平面へ投影して流下ベクトルを作る
	float3 totalForce = float3(0.0, -9.8, 0.0)
		+ localWind * lerp(2.1, 4.4, saturate(isSkirtZone * 0.75 + hair * 0.45 + gust * 0.35))
		+ swayForce;
	float3 fTan = totalForce - n * dot(totalForce, n);
	float fLen = length(fTan);
	if (fLen < 0.25) {
		float3 fallback = float3(localWind.x + 0.01, -0.5, localWind.z) - n * dot(float3(localWind.x + 0.01, -0.5, localWind.z), n);
		fLen = max(length(fallback), 1e-4);
		fTan = fallback;
	}
	flowWorld = fTan / fLen;
	float3 crossWorld = cross(n, flowWorld);
	float crLen = length(crossWorld);
	crossWorld = crLen > 1e-4 ? (crossWorld / crLen) : float3(1, 0, 0);

	// キャラローカル空間へ変換し、回転・移動しても肌や衣装の上を自然に滑り落ちるトライプラナー流下座標を作る
	float3 nLoc = float3(dot(n, axR), dot(n, axU), dot(n, axF));
	float3 flowLoc = float3(dot(flowWorld, axR), dot(flowWorld, axU), dot(flowWorld, axF));
	float3 wTri = pow(abs(nLoc), 3.5);
	float wSum = max(wTri.x + wTri.y + wTri.z, 1e-4);
	wTri /= wSum;

	float animRate = lerp(0.16, lerp(1.08, 1.62, stormBoost), saturate(rainActive * 0.90 + simHit * 0.45));
	float tFlow = Eye.w * animRate;
	float wallMask = saturate(1.0 - abs(n.y) * 0.60 + 0.24);

	// 雨上がり・晴天移行時のきめ細かい段階乾燥マスク：
	// 1) 頭・顔・肩・腕の上側や日向・風上から先に表面の濡れ艶と水滴が引き（keepSurface）
	// 2) 続いて布繊維の濃い濡れ染みが谷間・ひだ・スカート裾へと退きながら乾き切る（keepFiber）
	float keepSurface = 1.0;
	float keepFiber = 1.0;
	if (dryTop > 0.008) {
		float topFirst = smoothstep(0.08, 0.88, localY);
		float sunFace = saturate(dot(n, normalize(LightDir.xyz)) * 0.42 + 0.42);
		float sunWindFace = sunFace * 0.56 + windwardHit * 0.44;
		float fiberMottle = fbm2(localP.xy * 11.4 + localP.z * 9.6 + actorSeed * 0.19);
		float dryExpo = topFirst * 0.56 + sunWindFace * 0.24 + fiberMottle * 0.20;
		keepSurface = smoothstep(dryTop * 1.44 - 0.10, dryTop * 1.44 - 0.48, dryExpo);
		keepFiber = smoothstep(dryTop * 1.26 + 0.12, dryTop * 1.26 - 0.34, dryExpo - isSkirtZone * 0.16);
	}

	float2 fXY = float2(flowLoc.x, flowLoc.y);
	float lXY = length(fXY);
	fXY = lXY > 0.08 ? (fXY / lXY) : float2(0.0, -1.0);
	float2 pXY = float2(-fXY.y, fXY.x);

	float2 fZY = float2(flowLoc.z, flowLoc.y);
	float lZY = length(fZY);
	fZY = lZY > 0.08 ? (fZY / lZY) : float2(0.0, -1.0);
	float2 pZY = float2(-fZY.y, fZY.x);

	float wPlaneSum = max(wTri.z + wTri.x, 1e-3);
	float wZ = wTri.z / wPlaneSum;
	float wX = wTri.x / wPlaneSum;

	// 雨粒の着弾スポットからじわじわ染み広がる濡れ斑（2スケール合成＋上面着弾）
	float spRingXY1, spRingXY2, spRingZY1, spRingTOP;
	float impXY1 = WetImpactPatch(localP.xy, fXY, pXY, Eye.w, 10.5, simHit * expose, simSoak * (0.48 + 0.52 * expose), 1.7 + actorSeed, spRingXY1);
	float impXY2 = WetImpactPatch(localP.xy, fXY, pXY, Eye.w * 1.18, 19.5, simHit * expose, simSoak * (0.42 + 0.58 * expose), 6.3 + actorSeed, spRingXY2);
	float impZY1 = WetImpactPatch(localP.zy, fZY, pZY, Eye.w, 10.5, simHit * expose, simSoak * (0.48 + 0.52 * expose), 11.9 + actorSeed, spRingZY1);
	float impTop = 0.0;
	spRingTOP = 0.0;
	if (wTri.y > 0.08 && n.y > 0.16) {
		float2 wDir2 = length(wGlob) > 0.02 ? normalize(wGlob) : float2(0.7, 0.7);
		float2 wPerp2 = float2(-wDir2.y, wDir2.x);
		impTop = WetImpactPatch(localP.xz, wDir2, wPerp2, Eye.w * 0.9, 13.0, simHit, simSoak, 19.4 + actorSeed, spRingTOP);
	}
	float impactWet = lerp(max(impXY1, impXY2 * 0.88) * wZ + impZY1 * wX, impTop, wTri.y * 0.68) * expose;
	splashRingOut = lerp(max(spRingXY1, spRingXY2 * 0.85) * wZ + spRingZY1 * wX, spRingTOP, wTri.y * 0.68) * expose;

	// 上から下へ流れた水が下半身・裾・顎・指先・下向き縁に集まる（simHem と連動）
	float downRunoff = smoothstep(0.95, 0.10, localY) * simHem * 0.72;
	float edgeHang = saturate(-n.y * 1.28 + 0.14) * (simSoak * 0.30 + simHem * 0.44);
	float hemPool = isSkirtZone * smoothstep(0.54, 0.14, localY) * simHem * 0.96;
	// 衣装の折り目・谷間と雨の当たる面で濃淡を残す（豪雨では全身ずぶ濡れ感が増しつつ、乾き始めはひだの奥に濡れ色が残る）
	float foldWeave = fbm2(localP.xy * 7.8 + localP.z * 6.4 + actorSeed * 0.13);
	float shelterCrease = saturate(-n.y * 0.85 + 0.25) * (1.0 - hemPool * 0.78);
	float drenchBoost = lerp(1.0, 1.22, saturate(simSoak * 1.25 - 0.35));
	float soakBase = simSoak * drenchBoost * (windwardHit * 0.54 + topHit * 0.44 + 0.20) * lerp(0.58, 1.26, foldWeave) * (1.0 - shelterCrease * 0.36) * keepFiber;

	// 1) 合流して上から下・風下へ流れる滑らかな水筋（鳥肌にならない太く緩やかな透明リビュレット）
	float uRivXY = dot(localP.xy, pXY) * 5.6 + (fbm3(localP.xy * 2.9 + float2(actorSeed * 0.1, -tFlow * 0.10)) - 0.5) * 0.88;
	float vRivXY = dot(localP.xy, fXY) * 3.8 - tFlow * 1.62;
	float uRivZY = dot(localP.zy, pZY) * 5.6 + (fbm3(localP.zy * 2.9 + float2(1.7 + actorSeed * 0.1, -tFlow * 0.10)) - 0.5) * 0.88;
	float vRivZY = dot(localP.zy, fZY) * 3.8 - tFlow * 1.62;

	float laneXY = frac(uRivXY) - 0.5;
	float laneZY = frac(uRivZY) - 0.5;
	float widthXY = 0.13 + 0.070 * vnoise(float2(floor(uRivXY) * 2.1, vRivXY * 0.45));
	float widthZY = 0.13 + 0.070 * vnoise(float2(floor(uRivZY) * 2.1 + 5.3, vRivZY * 0.45));
	float pulseXY = 0.48 + 0.52 * smoothstep(0.10, 0.88, vnoise(float2(floor(uRivXY) * 3.7, vRivXY * 0.85)));
	float pulseZY = 0.48 + 0.52 * smoothstep(0.10, 0.88, vnoise(float2(floor(uRivZY) * 3.7 + 9.1, vRivZY * 0.85)));

	float qRivXY = clamp(laneXY / widthXY, -1.0, 1.0);
	float qRivZY = clamp(laneZY / widthZY, -1.0, 1.0);
	float hRivXY = max(1.0 - qRivXY * qRivXY, 0.0); hRivXY = hRivXY * hRivXY * pulseXY;
	float hRivZY = max(1.0 - qRivZY * qRivZY, 0.0); hRivZY = hRivZY * hRivZY * pulseZY;
	float gRivXY = -3.8 * qRivXY * max(1.0 - qRivXY * qRivXY, 0.0) * pulseXY;
	float gRivZY = -3.8 * qRivZY * max(1.0 - qRivZY * qRivZY, 0.0) * pulseZY;

	// 雨粒の着弾・浸潤（impactWet / soakBase）と流下（downRunoff / hemPool）から水膜と吸水度を決定
	wetFilm = saturate((max(impactWet * 0.98, soakBase * 0.94) + downRunoff * 0.92 + edgeHang) * keepSurface + hemPool * 0.82 * keepFiber);
	float rivGate = saturate((wetFilm - 0.03) * 1.65) * saturate(simHit * 0.92 + simSoak * 1.15) * lerp(0.35, 1.0, keepSurface);
	rivMask = (hRivXY * wZ + hRivZY * wX) * wallMask * rivGate;
	float rivCrossGrad = (gRivXY * wZ + gRivZY * wX) * wallMask * rivGate;

	// 水筋が通った跡と雨粒着弾スポットが濃く濡れ、乾き残る布ひだ・裾とのリアルなコントラストを作る
	clothSoak = saturate(max(impactWet * 0.98 * keepSurface, soakBase) + rivMask * 0.52 + (downRunoff * 0.95 + hemPool) * keepFiber);
	wetFilm = saturate(wetFilm + rivMask * 0.40);

	// 2) 肌や衣装の上に結んで成長しながら下・裾揺れ方向へ滑り落ちる透明な立体水滴（素肌には鎖骨・胸元・肩・太ももに細かな玉の雫も結ぶ）
	float2 dgA_XY, dgB_XY, dgA_ZY, dgB_ZY;
	float wkA_XY, wkB_XY, wkA_ZY, wkB_ZY;
	float dA_XY = WetTeardropPlane(localP.xy, fXY, pXY, tFlow, 12.5, 6.8, 0.54, 1.13 + actorSeed, dgA_XY, wkA_XY);
	float dB_XY = WetTeardropPlane(localP.xy, fXY, pXY, tFlow * 1.24, 21.0, 11.2, 0.60, 4.71 + actorSeed, dgB_XY, wkB_XY) * 0.88;
	float dA_ZY = WetTeardropPlane(localP.zy, fZY, pZY, tFlow, 12.5, 6.8, 0.54, 8.39 + actorSeed, dgA_ZY, wkA_ZY);
	float dB_ZY = WetTeardropPlane(localP.zy, fZY, pZY, tFlow * 1.24, 21.0, 11.2, 0.60, 12.6 + actorSeed, dgB_ZY, wkB_ZY) * 0.88;
	if (skin > 0.35) {
		float2 dgC_XY, dgC_ZY; float wkC_XY, wkC_ZY;
		float dC_XY = WetTeardropPlane(localP.xy, fXY, pXY, tFlow * 0.72, 29.0, 18.0, 0.64, 23.1 + actorSeed, dgC_XY, wkC_XY) * 0.76;
		float dC_ZY = WetTeardropPlane(localP.zy, fZY, pZY, tFlow * 0.72, 29.0, 18.0, 0.64, 29.7 + actorSeed, dgC_ZY, wkC_ZY) * 0.76;
		if (dC_XY > max(dA_XY, dB_XY)) { dB_XY = dC_XY; dgB_XY = dgC_XY; }
		if (dC_ZY > max(dA_ZY, dB_ZY)) { dB_ZY = dC_ZY; dgB_ZY = dgC_ZY; }
	}

	float dXY = max(dA_XY, dB_XY);
	float2 gXY = (dA_XY >= dB_XY) ? dgA_XY : (dgB_XY * 0.88);
	float dZY = max(dA_ZY, dB_ZY);
	float2 gZY = (dA_ZY >= dB_ZY) ? dgA_ZY : (dgB_ZY * 0.88);
	float wake = (max(wkA_XY, wkB_XY) * wZ + max(wkA_ZY, wkB_ZY) * wX) * wallMask;

	// 上面（肩・鎖骨・頭頂・胸上端）に当たった雨粒の丸い透明水滴
	float topDrop = 0.0;
	float2 topGrad = 0;
	if (wTri.y > 0.08 && n.y > 0.16) {
		float2 wDir2 = length(wGlob) > 0.02 ? normalize(wGlob) : float2(0.7, 0.7);
		float2 wPerp2 = float2(-wDir2.y, wDir2.x);
		float wkTop;
		topDrop = WetTeardropPlane(localP.xz, wDir2, wPerp2, tFlow * 0.55, 15.0, 13.0, 0.55, 17.3 + actorSeed, topGrad, wkTop) * wTri.y * saturate(n.y * 1.18);
	}

	float dropAct = saturate(simHit * 0.78 + wetFilm * 0.96) * keepSurface * (hair > 0.5 ? 0.50 : 1.0);
	dropDome = (lerp(dXY * wZ + dZY * wX, topDrop, wTri.y * 0.65)) * dropAct;
	rivMask = saturate(rivMask + wake * 0.68 * dropAct);
	clothSoak = saturate(clothSoak + wake * 0.38 * dropAct);

	// 2D勾配を接平面の crossWorld / flowWorld へ合成し、どのカメラ角度からでも空光を屈折・反射する3D透明凸レンズ水滴法線を作る
	float gCross = ((dot(gXY, pXY) * wZ + dot(gZY, pZY) * wX) * 0.72 + rivCrossGrad * 0.28) * dropAct;
	float gAlong = ((dot(gXY, fXY) * wZ + dot(gZY, fZY) * wX) * 0.72 - splashRingOut * 0.42) * dropAct;
	float pendantRim = edgeHang * saturate(wetFilm * 1.40);
	gAlong -= pendantRim * 0.32;
	nWater = normalize(n - crossWorld * gCross - flowWorld * gAlong);
}

// 個体別気候シミュレーション（ClimSimA/B）を体・アバターへ視覚化
// Lit 前：アルベド・粗さ・F0（寒さ赤らみ、火照り、降灰黒ずみ、砂塵、積雪、霧結露、泥水筋）
void ApplyCharClimSimSurf(inout float3 albedo, inout float rough, inout float3 f0,
	float3 n, float3 localP, float skin, float hair, float person, float matKind)
{
	[branch] if (WetSim.w <= 0.01 || (person < 0.5 && hair < 0.5)) return;
	float chill = saturate(ClimSimA.x);
	float heat = saturate(ClimSimA.y);
	float ash = saturate(ClimSimA.z);
	float sand = saturate(ClimSimA.w);
	float snow = saturate(ClimSimB.x);
	float mist = saturate(ClimSimB.y);
	float mud = saturate(ClimSimB.w);
	float seed = WetSim.w * 37.0;
	float localY = saturate(localP.y / 1.62);
	float topFace = saturate(n.y * 0.72 + 0.28);
	float cheekZone = saturate(1.0 - abs(localY - 0.78) * 4.2) * saturate(abs(localP.x) * 2.4 + 0.15);
	float tipZone = saturate(1.0 - abs(localY - 0.82) * 5.5) * (1.0 - saturate(abs(localP.x) * 3.5));
	float earZone = saturate(1.0 - abs(localY - 0.80) * 5.0) * saturate(abs(localP.x) * 3.8 - 0.55);
	float knuckle = saturate(1.0 - abs(localY - 0.48) * 3.6) * saturate(abs(localP.x) * 2.8 - 0.35);
	float kneeZone = saturate(1.0 - abs(localY - 0.28) * 4.0);
	float flushMask = saturate(cheekZone * 1.15 + tipZone * 0.85 + earZone * 0.70 + knuckle * 0.35 + kneeZone * 0.22);
	float mott = fbm2(localP.xy * 9.4 + localP.z * 7.2 + seed * 0.17);

	if (chill > 0.04 && skin > 0.30) {
		float blushAmt = chill * flushMask * (0.55 + mott * 0.45);
		albedo = lerp(albedo, albedo * float3(1.18, 0.72, 0.68), blushAmt * 0.52);
		rough = lerp(rough, min(rough + 0.04, 0.72), chill * 0.22);
	}
	if (heat > 0.05) {
		float glowAmt = heat * (skin > 0.30 ? (0.42 + flushMask * 0.58) : 0.18);
		if (skin > 0.30) {
			albedo = lerp(albedo, albedo * float3(1.10, 0.92, 0.86), glowAmt * 0.38);
			rough = lerp(rough, 0.08, heat * 0.35 * (0.55 + flushMask * 0.45));
			f0 = lerp(f0, float3(0.045, 0.043, 0.040), heat * 0.40);
		}
		if (skin < 0.25 && hair < 0.5 && matKind >= -0.05) {
			float collar = saturate(1.0 - abs(localY - 0.72) * 3.8) * (0.4 + topFace * 0.6);
			float damp = heat * collar * (0.55 + mott * 0.45);
			albedo = lerp(albedo, pow(max(albedo, 1e-4), 1.18) * 0.78, damp * 0.55);
		}
	}
	if (ash > 0.03) {
		float soot = ash * (topFace * 0.72 + (1.0 - localY) * 0.18 + mott * 0.28) * (hair > 0.5 ? 1.15 : 1.0);
		albedo = lerp(albedo, albedo * float3(0.22, 0.18, 0.16), saturate(soot * 0.78));
		rough = lerp(rough, min(rough + 0.12, 0.85), ash * 0.35);
	}
	if (sand > 0.03) {
		float dustZone = saturate((1.0 - localY) * 1.15) * 0.70 + topFace * 0.30;
		float dust = sand * dustZone * (0.55 + mott * 0.45);
		albedo = lerp(albedo, lerp(albedo, float3(0.78, 0.62, 0.38), 0.72), dust * 0.58);
		rough = lerp(rough, min(rough + 0.10, 0.88), sand * 0.30);
	}
	if (snow > 0.04) {
		float pile = snow * pow(saturate(topFace), 1.35) * (0.55 + mott * 0.45) * lerp(1.0, 0.55, hair);
		albedo = lerp(albedo, lerp(albedo, float3(0.92, 0.96, 1.0), 0.88), pile * 0.72);
		rough = lerp(rough, 0.55, pile * 0.40);
	}
	if (mist > 0.05 && chill < 0.55) {
		float dew = mist * (hair > 0.5 ? 0.85 : (skin > 0.3 ? 0.45 : 0.30)) * (0.4 + topFace * 0.6);
		rough = lerp(rough, 0.12, dew * 0.28);
		f0 = lerp(f0, float3(0.04, 0.042, 0.045), dew * 0.35);
	}
	if (mud > 0.04) {
		float ringTmp;
		float streak = WetImpactPatch(localP.xy, float2(0.08, -1.0), float2(1.0, 0.0), Eye.w * 0.2, 7.5, mud, mud * 0.85, 55.0 + seed, ringTmp);
		float mudMask = streak * smoothstep(0.95, 0.08, localY) * mud;
		albedo = lerp(albedo, lerp(albedo, float3(0.28, 0.22, 0.16), 0.75), mudMask * 0.70);
	}
}

// Lit 後：汗艶・吐息霜・雪きらめき・霧露の加算ハイライト
void ApplyCharClimSimLit(inout float3 col, float3 n, float3 v, float3 localP, float skin, float hair, float person, float sh)
{
	[branch] if (WetSim.w <= 0.01 || (person < 0.5 && hair < 0.5)) return;
	float chill = saturate(ClimSimA.x);
	float heat = saturate(ClimSimA.y);
	float snow = saturate(ClimSimB.x);
	float mist = saturate(ClimSimB.y);
	float seed = WetSim.w * 37.0;
	float localY = saturate(localP.y / 1.62);
	float topFace = saturate(n.y * 0.72 + 0.28);
	float cheekZone = saturate(1.0 - abs(localY - 0.78) * 4.2) * saturate(abs(localP.x) * 2.4 + 0.15);
	float tipZone = saturate(1.0 - abs(localY - 0.82) * 5.5) * (1.0 - saturate(abs(localP.x) * 3.5));
	float earZone = saturate(1.0 - abs(localY - 0.80) * 5.0) * saturate(abs(localP.x) * 3.8 - 0.55);
	float flushMask = saturate(cheekZone * 1.15 + tipZone * 0.85 + earZone * 0.70);
	float mott = fbm2(localP.xy * 9.4 + localP.z * 7.2 + seed * 0.17);

	if (chill > 0.04 && skin > 0.30) {
		float blushAmt = chill * flushMask * (0.55 + mott * 0.45);
		col = lerp(col, col * float3(1.10, 0.90, 0.92) + float3(0.055, 0.010, 0.016), blushAmt * 0.42);
		if (chill > 0.55 && topFace > 0.35)
			col += float3(0.86, 0.95, 1.0) * Sparkle(localP.xz + localP.y, Eye.w, 28.0, 0.962) * chill * topFace * 0.28;
	}
	if (heat > 0.05) {
		float glowAmt = heat * (skin > 0.30 ? (0.42 + flushMask * 0.58) : 0.18);
		if (skin > 0.30)
			col = lerp(col, col * float3(1.08, 0.95, 0.90) + float3(0.04, 0.012, 0.006), glowAmt * 0.40);
		float sweatFilm = heat * topFace * (skin > 0.25 ? 0.85 : 0.35) * (0.55 + mott * 0.45);
		if (sweatFilm > 0.04) {
			float3 l = normalize(LightDir.xyz);
			float3 h = normalize(l + v);
			float ndh = saturate(dot(n, h));
			float3 skyH = normalize(v * 0.7 + float3(0, 0.55, 0));
			float ndSky = saturate(dot(n, skyH));
			col += SunTint() * pow(ndh, 70.0) * sweatFilm * 0.22 * (0.4 + 0.6 * sh);
			col += float3(0.90, 0.96, 1.0) * pow(ndSky, 28.0) * sweatFilm * 0.16;
			float beadRing;
			float bead = WetImpactPatch(localP.xy, float2(0, -1), float2(1, 0), Eye.w * 0.55, 26.0, heat * 0.85, heat * 0.55, 41.0 + seed, beadRing);
			col += float3(0.92, 0.97, 1.0) * bead * heat * (skin > 0.3 ? 0.28 : 0.12);
		}
	}
	if (snow > 0.04) {
		float pile = snow * pow(saturate(topFace), 1.35) * (0.55 + mott * 0.45) * lerp(1.0, 0.55, hair);
		float3 frost = float3(0.92, 0.96, 1.0);
		col = lerp(col, max(col, frost * 0.85), pile * 0.45);
		if (pile > 0.12)
			col += frost * Sparkle(localP.xz * 1.4 + localP.y, Eye.w * 0.6, 18.0, 0.948) * pile * 0.35;
	}
	if (mist > 0.05 && chill < 0.55) {
		float dew = mist * (hair > 0.5 ? 0.85 : (skin > 0.3 ? 0.45 : 0.30)) * (0.4 + topFace * 0.6);
		col += float3(0.88, 0.94, 1.0) * fbm2(localP.xy * 22.0 + seed) * dew * 0.12 * (0.5 + 0.5 * sh);
	}
}

// 雨・強雨・雹は下へ筋を引き、裾と下向きの面で溜まる。雪は上面に残り、灰は上面から筋になって落ちる。暑い昼は肌を汗が伝う。
float3 RainSlide(float3 col, float3 albedo, float3 n, float3 v, float3 w, float3 localP, float sh, float hairAmt, float flesh, float person)
{
	float rain = RainAmt();
	float wx = Wx.x;
	float snow = (wx > 1.5 && wx < 2.5) ? 1.0 : 0.0;
	float ash = (wx > 2.5 && wx < 3.5) ? 1.0 : 0.0;
	float hail = (wx > 6.5 && wx < 7.5) ? 0.7 : 0.0;
	float hot = HotAmt();
	// キャラ・アバターの雨濡れと水滴は PSM 内の物理2層シェーダ（EvalCharRainPhys）で処理するため二重掛けしない
	float water = (person > 0.5 || hairAmt > 0.5) ? (hail * 0.45) : max(rain, hail);
	[branch] if (water < 0.01 && snow < 0.5 && ash < 0.5 && hot < 0.04) return col;
	float3 pRef = (person > 0.5 || hairAmt > 0.5) ? localP : w;
	float3 up = float3(0, 1, 0);
	float ny = dot(n, up);
	float3 upHill = up - n * ny;
	float sl = length(upHill);
	float3 downV = sl > 1e-3 ? -upHill / sl : float3(0, -1, 0);
	float3 across = cross(n, downV);
	float al = length(across);
	across = al > 1e-3 ? across / al : float3(1, 0, 0);
	float side = dot(pRef, across);
	float along = dot(pRef, downV);
	float sky = saturate(ny);
	float wall = saturate(sl);
	float hang = saturate(-ny);
	float laneN = lerp(8.0, 14.0, hairAmt);
	float lane = abs(frac(side * laneN + fbm2(pRef.xz * 1.6) * 0.28) - 0.5);
	float path = smoothstep(0.455, 0.5, 0.5 - lane);
	float spd = lerp(1.35, 2.6, saturate(water)) * lerp(0.85, 1.35, hairAmt);
	float flow = along * lerp(14.0, 24.0, hairAmt) - Eye.w * spd;
	float bead = pow(saturate(sin(flow) * 0.5 + 0.5), lerp(7.0, 11.0, hairAmt));
	float tail = pow(saturate(sin(flow + 0.7) * 0.5 + 0.5), 2.4) * path;
	float run = bead * path * wall;
	float tip = hang * (0.35 + bead) * (0.45 + path);
	float film = sky * (0.3 + 0.7 * fbm2(pRef.xz * 5.2 + float2(0.0, -Eye.w * 0.08)));
	float3 l = normalize(LightDir.xyz);
	float3 h = normalize(l + v);
	float ndl = saturate(dot(n, l));
	float ndh = saturate(dot(n, h));
	if (water > 0.01) {
		float wet = saturate((film * 0.75 + run * 1.4 + tail * 0.65 + tip * 0.75 + wall * 0.12) * water);
		col *= lerp(1.0, float3(0.72, 0.78, 0.84), saturate(wet * 0.55));
		float gloss = pow(ndh, 64.0);
		col += float3(0.78, 0.90, 1.0) * gloss * ndl * sh * wet * 0.52;
		col += float3(0.86, 0.94, 1.0) * (run * 0.75 + tail * 0.36 + tip * 0.85) * water * (0.55 + 0.45 * sh);
	}
	if (snow > 0.5) {
		float cling = sky * (0.4 + 0.6 * fbm2(pRef.xz * 5.5));
		col = lerp(col, float3(0.93, 0.96, 1.0), cling * 0.5);
		float meltSpd = 0.42 * (1.0 + saturate(AirL.w / 12.0) * 0.65);
		float mf = along * 12.0 - Eye.w * meltSpd;
		float melt = pow(saturate(sin(mf) * 0.5 + 0.5), 6.0) * path * wall;
		col += float3(0.92, 0.96, 1.0) * (melt * 0.7 + tip * cling * 0.45);
		col *= lerp(1.0, float3(0.82, 0.88, 0.94), melt * 0.35);
	}
	if (ash > 0.5) {
		float dust = sky * (0.45 + 0.55 * fbm2(pRef.xz * 3.6 + float2(Eye.w * 0.02, 0.0)));
		col = lerp(col, col * float3(0.32, 0.28, 0.26), dust * 0.62);
		float af = along * 9.0 - Eye.w * 0.28;
		float smear = pow(saturate(sin(af) * 0.5 + 0.5), 3.0) * path * wall;
		col = lerp(col, float3(0.20, 0.16, 0.14), smear * 0.72 + tip * dust * 0.4);
	}
	if (hot > 0.04 && flesh > 0.4 && hairAmt < 0.5) {
		float2 sweatGrad; float sweatWake;
		float2 fSw = float2(0.0, -1.0), pSw = float2(1.0, 0.0);
		float sDrop = WetTeardropPlane(pRef.xy + pRef.zy * 0.35, fSw, pSw, Eye.w * 0.32, 14.0, 9.0, 0.84, 21.5, sweatGrad, sweatWake);
		float sheen = (sky * 0.55 + wall * 0.35) * saturate(0.45 + 0.55 * fbm3(pRef.xz * 5.0 + pRef.y * 2.5));
		col = lerp(col, pow(max(col, 1e-4), float3(1.04, 1.08, 1.10)), sheen * hot * 0.35);
		float3 nSw = normalize(n - across * sweatGrad.x * 0.32 - downV * sweatGrad.y * 0.32);
		float ndhSw = saturate(dot(nSw, h));
		col += float3(1.0, 0.96, 0.92) * (pow(ndhSw, 42.0) * sheen * 0.14 + pow(ndhSw, 160.0) * sDrop * 0.85) * hot * (0.45 + 0.55 * sh);
	}
	return col;
}

float3 FamSkin(float3 painted, float3 n, float3 w, float slice)
{
	float scale = slice < 24.0 ? 8.6 : (slice < 52.0 ? 5.8 : 4.6);
	float3 skin = Tri(Skin, slice, w, n, scale);
	float sl = max(dot(skin, float3(0.30, 0.50, 0.20)), 0.04);
	float3 sN = (sl < 0.22) ? saturate(skin * (0.28 / sl)) : skin;
	float3 p = w * (slice < 24.0 ? 9.2 : 6.1);
	if (slice < 8.0) {
		float g = 0.52 + 0.48 * sin(p.y * 16.0 + fbm2(p.xz) * 5.0);
		sN *= lerp(float3(0.78, 0.62, 0.42), float3(1.12, 0.98, 0.78), saturate(g));
	} else if (slice < 16.0) {
		float sc = pow(saturate(sin(p.y * 42.0 + p.x * 3.5)), 9.0);
		float band = 0.82 + 0.18 * sin(p.y * 24.0);
		sN = (sN * band + sc * 0.22) * float3(1.05, 1.06, 1.08);
	} else if (slice < 24.0) {
		float wr = fbm3(p.xz * 0.85);
		sN *= lerp(0.78, 1.16, wr);
	} else if (slice < 40.0) {
		float st = abs(sin(p.x * 20.0 + p.z * 7.0 + fbm2(p.xz) * 2.5));
		sN *= lerp(0.62, 1.22, st);
	} else if (slice < 52.0) {
		float2 vg = VoronoiGap(p.xz * 3.4 + p.y * 2.2);
		sN *= lerp(0.55, 1.22, saturate(vg.y * 11.0));
		sN += 0.05 * step(vg.x, 0.07);
	} else if (slice < 64.0) {
		float2 t = p.xz * float2(4.4, 6.8);
		float sca = abs(sin(t.x) * sin(t.y + 0.5 * sin(t.x)));
		sN *= lerp(0.64, 1.26, saturate(sca));
	} else if (slice < 72.0) {
		float f = abs(sin(p.z * 22.0 + p.x * 5.0));
		sN *= lerp(0.7, 1.18, f);
	} else if (slice < 80.0) {
		sN = lerp(sN, sN.gbr * float3(0.7, 1.1, 1.15), 0.28 + 0.22 * sin(p.y * 9.0 + Eye.w));
	} else if (slice < 88.0) {
		sN *= 0.82 + 0.28 * fbm2(p.xz * 5.5);
	} else if (slice < 96.0) {
		float2 vg = VoronoiGap(p.xz * 1.55);
		sN *= lerp(0.78, 1.14, saturate(vg.y * 6.0));
	} else if (slice < 104.0) {
		sN *= 0.74 + 0.32 * fbm3(p.xz * 0.55);
	} else if (slice < 112.0) {
		sN *= 0.86 + 0.22 * fbm2(p.xz * 3.2);
	} else if (slice < 120.0) {
		float c = CausAt(p.xz, Eye.w * 0.28);
		sN = lerp(sN, sN * float3(0.45, 0.9, 1.15), c * 0.4);
	} else {
		sN = lerp(sN, sN * float3(1.45, 0.42, 0.18), 0.32 + 0.22 * sin(Eye.w * 3.2 + p.y));
	}
	float3 mat = saturate(sN * 0.48 + skin * 0.52);
	float pl = dot(painted, float3(0.30, 0.50, 0.20));
	float useP = smoothstep(0.08, 0.42, pl);
	float wep = step(slice, 23.5);
	float3 mixed = lerp(mat, saturate(painted * 0.38 + mat * 0.78), useP);
	return lerp(mixed, saturate(mat * 0.82 + painted * 0.28), wep);
}

GOut PSM(PSIn i)
{
	// 人・モンスター・服。カットの手前フェード（CamShell）は掛けない。
	// 人の体・服・髪（輪郭色 a>1.5）。地形の細かい法線は肌と布をまだらにし、浅い角度の縁の光は紺を灰色に飛ばす。
	const float person = OutlineColor.a > 1.5 ? 1. : 0.;
	float3 n = normalize(i.n);
	float3 v = normalize(Eye.xyz - i.w);
	// 人は両面で描く。襟やリボンは裏表 2 枚が同じ位置に重なり、裏の 1 枚が勝つと体側を向いた法線で灰色に沈む。
	// はっきり裏を向いた法線だけ返す（輪郭付近の 0 前後は触らない）。
	if (person > 0.5 && dot(n, v) < -0.1) n = -n;
	if (person < 0.5) n = DetailN(n, i.w);
	float4 tx = Tex.Sample(SL, i.uv);
	float3 albedo = tx.rgb * i.c.rgb;
	float matSlice = -1.0;
	// OutlineColor.a >= 3 が Skin スロット+3。武具・輸入敵は UV 無しで頂点色がアルベド。
	if (person > 0.5 && OutlineColor.a > 2.5 && OutlineColor.a < 131.5) {
		matSlice = OutlineColor.a - 3.0;
		float3 painted = albedo;
		float3 fam = FamSkin(painted, n, i.w, matSlice);
		float uv0 = step(abs(i.uv.x) + abs(i.uv.y), 1e-4);
		albedo = lerp(lerp(painted, fam, 0.48), fam, uv0);
	}
	if (abs(Params.w) > 0.001) {
		float m = 1. - SkinMask(albedo);
		albedo = lerp(albedo, saturate(HueRotate(albedo, Params.w)), m);
	}
	albedo *= Tint.rgb;
	float alpha = Tint.a;
	float3 emis = albedo * Params.z;
	float skin = SkinMask(albedo);
	float hair = (Params.y > 6.5 && Params.y < 7.5) ? 1 : 0;
	// CSSkin が体へ書いた整数。x=質感 y=1男 2女。髪と地形の UV は小数なのでここでは読まない。
	float matKind = 0;
	float sex = 0;
	if (person > 0.5 && hair < 0.5 && matSlice < 0.0) {
		float ux = round(i.uv.x);
		float uy = round(i.uv.y);
		if (abs(i.uv.x - ux) < 0.02 && abs(i.uv.y - uy) < 0.02 && uy > 0.5 && uy < 2.5 && ux >= -0.1 && ux < 8.5) {
			matKind = ux;
			sex = uy;
		}
	}
	const float rain = RainAmt();
	const bool hasActorWet = (WetSim.w > 0.01);
	const float actorWetMax = max(WetSim.x, max(WetSim.y, WetSim.z));
	const float wetEnv = hasActorWet ? saturate(actorWetMax) : saturate(max(rain, FxMore.x * 0.88));
	// VSSB（インスタンシング時 World=MIdent）でも正確にキャラ足元 0..1.65m のローカル座標を保持するよう頂点入力から直接受け取る
	float3 localSurfP = float3(i.mapxz.x, i.mapxz.z, i.mapxz.y);
	if (matKind < 0.5 && sex > 0.5) {
		skin = max(skin, sex > 1.5 ? 0.94 : 0.80);
		if (ReflectInfo.z < 0.5) {
			// 肌マイクロ凹凸をキャラローカルに固定し、濡れていくにつれて水膜が毛穴を満たして滑らかになる
			float drySkin = 1.0 - saturate(wetEnv * 1.18);
			float pore = fbm2(localSurfP.xz * 44.0 + localSurfP.y * 32.0);
			float pore2 = fbm2(localSurfP.xz * 96.0 - localSurfP.y * 68.0);
			albedo *= lerp(1.0, lerp(sex > 1.5 ? 0.980 : 0.988, sex > 1.5 ? 1.018 : 1.010, pore * 0.65 + pore2 * 0.35), 0.15 + 0.85 * drySkin);
			float3 tSkin = normalize(cross(abs(n.y) > 0.88 ? float3(1, 0, 0) : float3(0, 1, 0), n));
			float3 bSkin = cross(n, tSkin);
			n = normalize(n + (tSkin * (pore - 0.5) + bSkin * (pore2 - 0.5)) * (sex > 1.5 ? 0.042 : 0.068) * (0.12 + 0.88 * drySkin));
		}
	} else if (matKind > 0.5)
		skin = 0;
	float sh = ShadowAt(i.w, n);
	float rough = lerp(0.46, 0.66, skin);
	float3 f0 = lerp(float3(0.04, 0.04, 0.04), float3(0.03, 0.02, 0.015), skin);
	if (sex > 0.5 && matKind < 0.5) {
		if (sex > 1.5) {
			rough = 0.30;
			f0 = float3(0.040, 0.034, 0.030);
		} else {
			rough = 0.44;
			f0 = float3(0.032, 0.032, 0.031);
		}
	} else if (matKind > 0.5 && matKind < 1.5) {
		rough = 0.18; f0 = float3(0.052, 0.050, 0.048);
	} else if (matKind < 2.5 && matKind > 0.5) {
		rough = 0.40; f0 = float3(0.042, 0.034, 0.028);
	} else if (matKind < 3.5 && matKind > 0.5) {
		rough = 0.24; f0 = albedo * 0.62 + float3(0.06, 0.06, 0.065);
	} else if (matKind < 4.5 && matKind > 0.5) {
		rough = 0.74; f0 = float3(0.028, 0.028, 0.028);
	} else if (matKind < 5.5 && matKind > 0.5) {
		rough = 0.17; f0 = lerp(albedo, float3(0.74, 0.75, 0.78), 0.5);
	} else if (matKind < 6.5 && matKind > 0.5) {
		rough = 0.55; f0 = float3(0.038, 0.032, 0.034);
	} else if (matKind < 7.5 && matKind > 0.5) {
		rough = 0.15; f0 = float3(0.058, 0.058, 0.062);
	} else if (matKind > 0.5) {
		rough = 0.60; f0 = float3(0.032, 0.032, 0.032);
	}
	if (matSlice >= 0.0 && matSlice < 16.0) {
		rough = lerp(rough, 0.16, 0.72);
		f0 = lerp(f0, float3(0.68, 0.70, 0.74), 0.58);
	} else if (matSlice >= 22.0 && matSlice < 24.0) {
		rough = lerp(rough, 0.14, 0.65);
		f0 = lerp(f0, float3(0.90, 0.72, 0.22), 0.62);
	} else if (matSlice >= 40.0 && matSlice < 52.0) {
		rough = lerp(rough, 0.22, 0.45);
		f0 = lerp(f0, float3(0.09, 0.08, 0.06), 0.4);
	} else if (matSlice >= 72.0 && matSlice < 80.0) {
		rough = lerp(rough, 0.08, 0.7);
		f0 = lerp(f0, float3(0.06, 0.08, 0.09), 0.5);
	}
	float wetFilmC = 0.0, clothSoakC = 0.0, dropDomeC = 0.0, rivMaskC = 0.0, splashRingC = 0.0;
	float skinWetC = 0.0;
	float3 nWaterC = n;
	float3 flowWorldC = float3(0, -1, 0);
	const bool charWetOn = (wetEnv > 0.012) && (person > 0.5 || hair > 0.5);
	[branch] if (charWetOn) {
		EvalCharRainPhys(i.w, localSurfP, n, wetEnv, rain, skin, hair, matSlice >= 0.0 ? -1.0 : matKind,
			wetFilmC, clothSoakC, dropDomeC, rivMaskC, splashRingC, nWaterC, flowWorldC);
		if (hair > 0.5) {
			// 濡れ髪：雨粒から濡れ広がるにつれて束がしっとり締まり、深く艶やかな濡れ色になる
			albedo = pow(max(albedo, 1e-4), 1.26) * lerp(1.0, 0.44, wetFilmC * 0.94);
			rough = lerp(rough, 0.036, wetFilmC * 0.96);
			f0 = lerp(f0, float3(0.060, 0.062, 0.066), wetFilmC * 0.92);
		} else if (skin > 0.35) {
			// 濡れ肌：雨粒が当たった箇所と水筋がしっとり濃く血色を帯び、水膜の強い艶と乾き残り部分の対比が出る
			skinWetC = saturate(clothSoakC * 0.86 + wetFilmC * 0.52 + rivMaskC * 0.48 + dropDomeC * 0.50);
			float3 richSkin = pow(max(albedo, 1e-4), float3(1.16, 1.30, 1.38)) * float3(0.86, 0.76, 0.72);
			albedo = lerp(albedo, richSkin, skinWetC * 0.94);
			rough = lerp(rough, 0.038, skinWetC * 0.96);
			f0 = lerp(f0, float3(0.048, 0.047, 0.046), skinWetC * 0.94);
		} else {
			// アバター衣装・装備の雨粒浸潤シミュレーション：雨粒着弾斑・水筋・裾の保水に沿って濃淡をもって濡れ沈み、薄い白系衣装は肌がほのかに透ける
			float isMetal = ((matKind > 2.5 && matKind < 3.5) || (matKind > 4.5 && matKind < 5.5) || (matSlice >= 0.0 && matSlice < 24.0)) ? 1.0 : 0.0;
			float isSilkSheer = ((matKind > 0.5 && matKind < 1.5) || (matKind > 6.5 && matKind < 7.5)) ? 1.0 : 0.0;
			float isLeather = (matKind > 1.5 && matKind < 2.5) ? 1.0 : 0.0;
			float soak = clothSoakC * (1.0 - isMetal);
			if (soak > 0.005) {
				float origLum = dot(albedo, float3(0.30, 0.59, 0.11));
				float darkK = isLeather > 0.5 ? 0.44 : (isSilkSheer > 0.5 ? 0.42 : 0.31);
				// 水筋と着弾中心ほどもう一段深く濡れ沈み、均一な灰色シャツに見えないリアルな濡れむらを残す
				float streakDeep = lerp(1.0, 0.72, saturate(rivMaskC * 1.25 + dropDomeC * 0.95));
				float3 soaked = pow(max(albedo, 1e-4), 1.38) * darkK * streakDeep;
				// 白・淡色ブラウス等は雨で濡れて肩・胸・お腹へ密着した箇所から温かい肌色がしっとり透ける
				float bodyCling = saturate(n.y * 0.45 + 0.65) * soak;
				float clingTrans = saturate((origLum - 0.12) * 1.65) * bodyCling * (isSilkSheer > 0.5 ? 0.64 : 0.46);
				float3 warmFlesh = float3(0.58, 0.39, 0.33);
				soaked = lerp(soaked, lerp(soaked, warmFlesh, 0.56) + float3(0.055, 0.026, 0.020), clingTrans);
				albedo = lerp(albedo, soaked, saturate(soak * 0.97));
			}
			float coatWet = saturate(wetFilmC * 0.94 + rivMaskC * 0.52 + dropDomeC * 0.48);
			rough = lerp(rough, isMetal > 0.5 ? 0.038 : 0.045, coatWet * 0.95);
			f0 = lerp(f0, max(f0, float3(0.048, 0.050, 0.052)), coatWet * (1.0 - isMetal * 0.7));
		}
	} else if (!hasActorWet && rain > 0.01) {
		float coat = saturate(person * 0.88 + hair * 1.05);
		if (coat > 0.02) {
			float up = saturate(n.y * 0.65 + 0.35);
			float k = saturate(rain * coat * up);
			albedo *= lerp(1.0, 0.74, k * 0.55);
			rough = lerp(rough, 0.11, k * 0.85);
			f0 = lerp(f0, float3(0.045, 0.048, 0.052), k);
		}
	}
	float skinLit = skin * 0.85;
	if (matKind < 0.5 && sex > 1.5) skinLit = min(skin * 1.05, 1.0);
	else if (matKind < 0.5 && sex > 0.5) skinLit = skin * 0.70;
	if (charWetOn && skin > 0.35) skinLit = min(skinLit + skinWetC * 0.32, 1.28);
	// 個体別の寒暖・灰・砂・雪・霧・泥をアルベドへ載せてから照明
	ApplyCharClimSimSurf(albedo, rough, f0, n, localSurfP, skin, hair, person, matSlice >= 0.0 ? -1.0 : matKind);
	float3 col = Lit(albedo, n, v, rough, f0, sh, skinLit);
	ApplyCharClimSimLit(col, n, v, localSurfP, skin, hair, person, sh);
	const float3 lLight = normalize(LightDir.xyz);
	const float3 sunC = SunTint();
	const float coldK = ColdAmt();
	const float hotK = HotAmt();
	const float dryClothKeep = 1.0 - saturate(clothSoakC * 0.92);
	const float drySkinKeep = 1.0 - saturate(skinWetC * 0.94);
	// 布ベルベット光沢（乾いた繊維の産毛散乱。濡れると水膜に沈んで消え、代わりに水膜の鋭い艶へ置き換わる）
	if (person > 0.5 && hair < 0.5 && skin < 0.25 && matSlice < 0.0 && matKind < 0.5 && sex < 0.5) {
		float ndvC = saturate(dot(n, v));
		float sheen = pow(1.0 - ndvC, 3.0) * (0.45 + 0.55 * saturate(dot(n, lLight) * 0.5 + 0.5));
		col += lerp(albedo, sunC, 0.35) * sheen * 0.16 * dryClothKeep * (0.45 + 0.55 * sh);
	}
	if (person > 0.5 && hair < 0.5 && sex > 0.5) {
		float3 hS = normalize(lLight + v);
		float ndlS = saturate(dot(n, lLight) * 0.65 + 0.35);
		float ndvS = saturate(dot(n, v));
		float ndhS = saturate(dot(n, hS));
		float3 tngS = normalize(cross(abs(n.y) > 0.85 ? float3(1, 0, 0) : float3(0, 1, 0), n));
		float ahS = saturate(1.0 - dot(tngS, hS) * dot(tngS, hS));
		if (matKind < 0.5) {
			// 瞳の角膜キャッチライトと唇の自然な潤い（顔パーツの色相・輝度差から微細に判別）
			float lumF = dot(albedo, float3(0.30, 0.59, 0.11));
			float satF = max(albedo.r, max(albedo.g, albedo.b)) - min(albedo.r, min(albedo.g, albedo.b));
			float eyeGlint = saturate((0.36 - lumF) * 4.0) * saturate(0.45 - satF) * step(0.25, ndvS);
			float lipMask = saturate((albedo.r - max(albedo.g, albedo.b) - 0.10) * 5.0) * saturate(1.0 - abs(lumF - 0.45) * 2.4);
			if (eyeGlint > 0.05) {
				col += sunC * pow(ndhS, 140.0) * eyeGlint * (0.55 + 0.45 * sh) * 0.95;
				col += SkyAmb.rgb * pow(saturate(dot(n, normalize(float3(0.15, 0.85, 0.5) + v))), 90.0) * eyeGlint * 0.42;
			}
			if (lipMask > 0.05) {
				col += sunC * pow(ndhS, 42.0) * ndlS * lipMask * sh * (0.14 + skinWetC * 0.18);
			}
			if (sex > 1.5) {
				float edge = pow(1.0 - ndvS, 2.0);
				float fuzz = pow(1.0 - ndvS, 3.6);
				col += albedo * float3(1.14, 0.56, 0.44) * sunC * edge * 0.22 * (0.55 + 0.45 * sh);
				// 乾いた産毛散乱（fuzz）は肌が濡れると消え、粉っぽさのない艶やかな濡れ肌になる
				col += lerp(albedo, float3(1.0, 0.92, 0.88), 0.5) * fuzz * (0.07 + 0.05 * sh) * drySkinKeep;
				col += sunC * pow(ndhS, 16.0) * ndlS * sh * (0.058 + hotK * 0.04);
				col += sunC * pow(ndhS, 96.0) * ndlS * sh * (0.082 + hotK * 0.06);
			} else {
				float edge = pow(1.0 - ndvS, 2.6);
				col += albedo * float3(1.04, 0.68, 0.54) * sunC * edge * 0.09 * (0.6 + 0.4 * sh);
				col += sunC * pow(ndhS, 22.0) * ndlS * sh * (0.044 + hotK * 0.035);
				col += sunC * pow(ndhS, 76.0) * ndlS * sh * (0.036 + hotK * 0.04);
			}
			// 寒冷時のほのかな血色 / 高温時の上気と潤い
			if (coldK > 0.05) {
				float blush = pow(1.0 - ndvS, 1.8) * saturate(n.y * 0.5 + 0.5);
				col = lerp(col, col * float3(1.06, 0.94, 0.95) + float3(0.05, 0.012, 0.018), coldK * blush * 0.35);
			}
			if (hotK > 0.05) {
				col = lerp(col, col * float3(1.04, 0.96, 0.92), hotK * 0.16);
			}
		} else if (matKind < 1.5) {
			float silk = pow(saturate(sqrt(ahS) * ndhS), 28.0);
			float damp = saturate(1.2 - dot(albedo, float3(0.25, 0.55, 0.20)));
			col += albedo * sunC * silk * ndlS * sh * 0.32;
			col += sunC * silk * ndlS * sh * 0.10 * damp;
			col += albedo * pow(1.0 - ndvS, 2.5) * sh * 0.10 * dryClothKeep;
		} else if (matKind < 2.5) {
			float grain = (ReflectInfo.z > 0.5) ? 0.5 : fbm2(i.w.xz * 62.0 + i.w.y * 44.0);
			col *= lerp(0.95, 1.04, grain);
			col += sunC * pow(ndhS, 22.0) * ndlS * sh * 0.16;
		} else if (matKind < 3.5 || (matKind > 4.5 && matKind < 5.5)) {
			col += lerp(albedo, sunC, 0.35) * pow(ndhS, 56.0) * ndlS * sh * 0.38;
			col += SkyAmb.rgb * pow(1.0 - ndvS, 3.0) * 0.12;
		} else if (matKind < 4.5) {
			float weave = (ReflectInfo.z > 0.5) ? 0.5 : fbm2(i.w.xz * 82.0 + i.w.y * 64.0);
			col *= lerp(0.96, 1.03, weave);
			col += albedo * pow(1.0 - ndvS, 3.8) * sh * 0.065 * dryClothKeep;
		} else if (matKind < 6.5) {
			float sheen = pow(1.0 - ndvS, 2.1);
			col += lerp(albedo, float3(1.0, 0.90, 0.94), 0.45) * sunC * sheen * ndlS * sh * 0.28 * dryClothKeep;
		} else if (matKind < 7.5) {
			col += sunC * pow(1.0 - ndvS, 1.7) * sh * 0.18 * dryClothKeep;
			col += albedo * pow(ndhS, 36.0) * ndlS * sh * 0.12;
		} else {
			float fuzz = (ReflectInfo.z > 0.5) ? 0.5 : fbm2(i.w.xz * 42.0 + i.w.y * 30.0);
			col *= lerp(0.95, 1.03, fuzz);
			col += albedo * pow(1.0 - ndvS, 3.0) * sh * 0.085 * dryClothKeep;
		}
	}
	if (hair > 0.5) {
		// Marschner 風の二段シフト異方性ハイライト（束ごとの微細シフトで絹糸の天使の輪を作る）
		float3 hH = normalize(lLight + v);
		float3 tngH = normalize(cross(abs(n.y) > 0.92 ? float3(1, 0, 0) : float3(0, 1, 0), n));
		float strand = (ReflectInfo.z > 0.5) ? 0.5 : fbm2(i.w.xz * 56.0 + float2(i.w.y * 12.0, 0.0));
		float shift = (strand - 0.5) * 0.26;
		float3 t1 = normalize(tngH + n * (0.06 + shift));
		float3 t2 = normalize(tngH + n * (-0.16 + shift * 1.2));
		float ah1 = dot(t1, hH);
		float ah2 = dot(t2, hH);
		float ndhH = saturate(dot(n, hH));
		float ndlH = saturate(dot(n, lLight) * 0.7 + 0.3);
		float ndvH = saturate(dot(n, v));
		float spec1 = pow(saturate(sqrt(saturate(1.0 - ah1 * ah1)) * ndhH), 62.0);
		float spec2 = pow(saturate(sqrt(saturate(1.0 - ah2 * ah2)) * ndhH), 20.0);
		col *= lerp(0.94, 1.05, strand);
		col += sunC * spec1 * ndlH * sh * 0.34;
		col += saturate(albedo * albedo * 1.4 + albedo * 0.35) * sunC * spec2 * ndlH * sh * 0.28;
		float backHair = pow(saturate(dot(-lLight, v)), 2.5) * pow(1.0 - ndvH, 2.0);
		col += lerp(albedo, sunC, 0.35) * backHair * (0.28 + 0.32 * sh);
		if (coldK > 0.35) {
			float rime = Sparkle(i.w.xz + i.w.y, Eye.w, 24.0, 0.955) * saturate(n.y * 0.6 + 0.4);
			col += float3(0.86, 0.95, 1.0) * rime * coldK * 0.32;
		}
	}
	float rim = pow(1. - saturate(dot(n, v)), 3.) * Extra.z;
	// 段ごとの差を連続段で繋ぐ。最軽量でも柔らかい輪郭光を残す。
	float rimK = QLerp(QRank(), 0.55, 1.0, 1.0, 1.12, 1.35, 1.5, 1.7, 1.7);
	col += rim * rimK * sunC * (0.35 + 0.65 * sh);
	{
		float thc = FogColor.a;
		float3 tr = float3(1, 0.96, 0.82);
		if (thc < 0.5) tr = float3(0.98, 0.96, 0.66);
		else if (thc < 1.5) tr = float3(1.0, 0.62, 0.32);
		else if (thc < 2.5) tr = float3(0.62, 1.0, 0.50);
		else if (thc < 3.5) tr = float3(0.72, 0.90, 1.0);
		else if (thc < 4.5) tr = float3(1.0, 0.78, 0.38);
		else if (thc < 5.5) tr = float3(1.0, 0.42, 0.12);
		else if (thc < 6.5) tr = float3(0.50, 1.0, 0.42);
		else if (thc < 7.5) tr = float3(0.50, 0.72, 1.0);
		else if (thc < 8.5) tr = float3(0.32, 0.78, 1.0);
		else if (thc < 9.5) tr = float3(0.82, 0.95, 1.0);
		else if (thc < 10.5) tr = float3(0.64, 0.58, 1.0);
		else if (thc < 11.5) tr = float3(0.36, 0.86, 1.0);
		else if (thc < 12.5) tr = float3(0.86, 0.64, 1.0);
		else if (thc < 13.5) tr = float3(1.0, 0.78, 0.42);
		else if (thc < 14.5) tr = float3(0.80, 0.92, 1.0);
		else if (thc < 15.5) tr = float3(1.0, 0.92, 0.60);
		else tr = float3(1.0, 0.74, 0.88);
		float frC = pow(1.0 - saturate(dot(n, v)), 2.4);
		float rimA = QLerp(QRank(), 0.08, 0.1, 0.14, 0.18, 0.2, 0.24, 0.28, 0.28);
		col += tr * frC * rimA * (0.5 + 0.5 * sh) * (1. - person * 0.72);
	}
	col += emis;
	[branch] if (charWetOn) {
		// 透明クリアコート水膜（屈折率 1.333）＋雨粒着弾リング＋透明な水筋・雫のレンズ屈折＆全周スカイ艶
		// （白い紙片のようなベタ塗りは一切行わず、逆光や翼の影の中でも曇天の天頂空光を映して濡れ艶と半透明水滴を立体的に浮かび上がらせる）
		float3 hW = normalize(lLight + v);
		float3 skyZenithH = normalize(float3(v.x * 0.35, 0.94, v.z * 0.35) + v);
		// カメラ上方の雨空ドーム（逆光・影の中でも肩・鎖骨・胸・腕・太もも・スカートひだの立体曲面に濡れた水艶が走る）
		float3 camSkyDir = normalize(v * 0.84 + float3(0.0, 0.44, 0.0));
		float3 hCamSky = normalize(camSkyDir + v);
		float ndlW = saturate(dot(nWaterC, lLight));
		float ndvW = saturate(dot(nWaterC, v));
		float ndhW = saturate(dot(nWaterC, hW));
		float ndhSky = saturate(dot(nWaterC, skyZenithH));
		float ndhCam = saturate(dot(nWaterC, hCamSky));
		float coatMask = saturate(max(skinWetC, wetFilmC * 0.94) + rivMaskC * 0.65 + dropDomeC * 1.0);

		// 透明な水滴・水筋内部のレンズ屈折：中心は完全に透明で下地を見せ、上縁の全反射陰と下縁の半透明コースティクスで水の立体感を出す
		if (dropDomeC > 0.006 || rivMaskC > 0.012 || splashRingC > 0.008) {
			float3 refractKey = normalize(camSkyDir * 0.55 + float3(0.0, 0.65, 0.0) + lLight * 0.35);
			float lensFocus = saturate(dot(n - nWaterC, refractKey * 0.62 + flowWorldC * 0.68) * 2.9);
			float lensShade = saturate(dot(nWaterC - n, refractKey * 0.68 - flowWorldC * 0.45) * 2.6);
			col *= lerp(1.0, 0.72, lensShade * saturate(dropDomeC * 1.55 + rivMaskC * 0.65 + splashRingC * 0.75));
			// 濃い紫や黒の衣装の上でも水滴下縁の屈折光が半透明に輝くよう、空光ベースの透過コースティクスを加算
			float3 skyTint = lerp(SkyAmb.rgb * 1.25, float3(0.86, 0.93, 1.0), 0.52);
			float3 causticCol = max(albedo * 1.35, skyTint * 0.34) * lerp(sunC, skyTint, 0.55);
			col += causticCol * lensFocus * (dropDomeC * 0.88 + rivMaskC * 0.38 + splashRingC * 0.55) * (0.68 + 0.32 * sh);
		}

		// 水膜のフレネル反射（正面 F0=2% は透明、輪郭と水滴の曲面縁だけ雨空をシャープに映す）
		float fresGrazing = 0.02 + 0.98 * pow(1.0 - ndvW, 4.0);
		float3 rWater = reflect(-v, nWaterC);
		float coatMip = lerp(1.05, 0.05, saturate(dropDomeC * 1.85 + rivMaskC * 0.95));
		float3 envW = (Q.x < 0.5) ? SphereLookupEarly(rWater) : EnvMap.SampleLevel(CL, rWater, coatMip).rgb;
		float3 skyReflect = max(lerp(SkyAmb.rgb * 1.25, envW, 0.68), float3(0.42, 0.48, 0.58));
		float skyUp = saturate(rWater.y * 0.68 + 0.48);
		col += skyReflect * fresGrazing * skyUp * coatMask * (skin > 0.35 ? 0.56 : 0.40) * (0.68 + 0.32 * sh);

		// 濡れ肌・濡れ衣装の立体曲面をなぞる雨空水膜艶＋透明水滴・水筋・雨粒着弾リングの鋭いスペキュラ三日月ハイライト
		float3 glintTint = lerp(sunC, float3(0.92, 0.97, 1.0), 0.56);
		float3 skyGlintCol = max(lerp(SkyAmb.rgb * 1.55, float3(0.90, 0.96, 1.0), 0.55), float3(0.72, 0.80, 0.92));
		float filmDirect = pow(ndhW, lerp(36.0, 68.0, hair)) * (0.24 + 0.76 * ndlW) * coatMask * 0.64;
		// 曇天ドームの柔らかな濡れ艶（肩・胸・腕・脚・プリーツの曲面に沿う液体光沢）
		float domeBroad = pow(ndhCam, skin > 0.35 ? 14.0 : 20.0) * saturate(nWaterC.y * 0.48 + 0.62) * coatMask * (skin > 0.35 ? 0.32 : 0.22);
		float domeCrisp = pow(ndhSky, 34.0) * saturate(nWaterC.y * 0.55 + 0.55) * coatMask * (skin > 0.35 ? 0.36 : 0.25);
		// 水滴の丸い上縁と水筋の稜線だけに結ぶ極小の透明水グレア（ベタ塗りではなく小さな光の粒として煌めく）
		float beadMask = saturate(dropDomeC * 1.95 + rivMaskC * 0.85 + splashRingC * 1.20);
		float dropSunSpec = pow(ndhW, 170.0) * (0.22 + 0.78 * ndlW) * beadMask * 1.55;
		float dropSkySpec = (pow(ndhSky, 90.0) * 0.95 + pow(ndhCam, 105.0) * 1.05) * beadMask;
		float rivSheen = pow(ndhCam, 44.0) * saturate(rivMaskC * 1.25 + splashRingC * 0.95) * 0.42;
		col += glintTint * (filmDirect + dropSunSpec) * (0.38 + 0.62 * sh)
			+ skyGlintCol * (domeBroad + domeCrisp + rivSheen + dropSkySpec * 1.22) * (0.72 + 0.28 * sh);

		// 濡れ髪の束に沿った水膜アニソトロピック光沢（逆光時でも天頂空光で濡れ束の艶が出る）
		if (hair > 0.5) {
			float3 tngW = normalize(cross(abs(nWaterC.y) > 0.92 ? float3(1, 0, 0) : float3(0, 1, 0), nWaterC));
			float ahW = dot(tngW, hW);
			float ahSky = dot(tngW, skyZenithH);
			float specH = pow(saturate(sqrt(saturate(1.0 - ahW * ahW)) * ndhW), 76.0) * ndlW * (0.42 + 0.58 * sh) * 0.62;
			float specHSky = pow(saturate(sqrt(saturate(1.0 - ahSky * ahSky)) * ndhSky), 44.0) * 0.34;
			col += glintTint * specH + skyGlintCol * specHSky * wetFilmC;
		}
	}
	float dewWeight = (person > 0.5 || hair > 0.5) ? ((charWetOn || hasActorWet) ? 0.0 : 0.38) : 1.0;
	if (dewWeight > 0.01)
		col = lerp(col, DewShade(col, albedo, n, v, sh, skin, hair), dewWeight);
	if (!hasActorWet && (person > 0.5 || hair > 0.5)) {
		float runWx = 0.0;
		float wxx = Wx.x;
		if (wxx > 1.5 && wxx < 3.5) runWx = 1.0;
		if (wxx > 6.5 && wxx < 7.5) runWx = 1.0;
		if (wxx > 8.5 && wxx < 9.5) runWx = 1.0;
		float thm = FogColor.a;
		if ((thm > 0.5 && thm < 1.5) || (thm > 3.5 && thm < 5.5)) {
			float hr = Wx.y;
			if (hr < 0.5 || (hr > 1.5 && hr < 3.5)) runWx = 1.0;
		}
		[branch] if (runWx > 0.01)
			col = RainSlide(col, albedo, n, v, i.w, localSurfP, sh, hair, skin, person);
	}
	col = ApplyFloodSubmerge(col, i.w, n, v, 1.0);
	col = FogAt(col, i.w);
	[branch] if (Extra.x > 0.001) {
		float nz = fbm2(i.w.xz * 7. + i.w.y * 5.);
		float cut = Extra.x * 1.1 - 0.05;
		clip(nz - cut);
		col += float3(1, 0.6, 0.25) * smoothstep(0.08, 0., nz - cut) * 2.;
	}
	col = lerp(col, float3(1, 1, 1), Extra.y);
	return Emit(float4(col, alpha), i.w);
}

float VeilClip(float3 w)
{
	if (Sight.y > -0.5) return 0.0;
	float2 muv = saturate(w.xz * (1.0 / 64.0));
	float g = GroundMarks.SampleLevel(CL, muv, 0).g;
	if (g < 0.03) return 0.0;
	float n = vnoise(w.xz * 3.8 + float2(Eye.w * 0.65, -Eye.w * 0.42)) * 0.65
		+ vnoise(w.xz * 9.5 - float2(Eye.w * 1.1, Eye.w * 0.8)) * 0.35;
	float thr = smoothstep(0.06, 0.76, g) * 1.12;
	float diff = n - thr;
	clip(diff);
	return saturate(1.0 - diff * 4.5) * smoothstep(0.03, 0.18, g);
}

GOut FallSheet(PSIn i, float thw, float3 albedo, float alpha)
{
	VeilClip(i.w);
	alpha = FadeA(alpha);
	float t = Eye.w;
	float g = GustAmt();
	float fromSky = step(i.c.a, 0.82);
	float lean = g * saturate((i.w.y + 9.0) / 28.0);
	float spd = lerp(2.4, 1.55, fromSky);
	float2 flow = float2(i.w.x * 5.4 + i.w.z * 1.8 + lean * 3.2, i.w.y * -2.6 + t * spd);
	float streak = pow(saturate(sin(flow.x * lerp(1.0, 0.72, fromSky)) * 0.5 + 0.5), lerp(1.6, 1.25, fromSky));
	float band = pow(saturate(sin(flow.y * lerp(2.2, 1.6, fromSky)) * 0.5 + 0.5), 3.4);
	float braid = pow(saturate(sin(flow.x * 1.8 + flow.y * 0.55 + lean) * 0.5 + 0.5), 2.2);
	float sheet = pow(saturate(sin(i.uv.x * 12.0 + i.w.y * 0.35 - t * spd) * 0.5 + 0.5), 1.4);
	float3 body = lerp(albedo * 0.52, float3(0.74, 0.9, 1), 0.42 + streak * 0.3);
	if (thw > 4.5 && thw < 5.5) body = lerp(body, float3(1, 0.42, 0.1), 0.4);
	else if (thw > 5.5 && thw < 6.5) body = lerp(body, float3(0.4, 0.62, 0.32), 0.28);
	else if (thw > 2.5 && thw < 3.5) body = lerp(body, float3(0.86, 0.94, 1), 0.22);
	else if (thw > 7.5 && thw < 8.5) body = lerp(body, float3(0.12, 0.4, 0.5), 0.5);
	else if (thw > 9.5 && thw < 10.5) body = lerp(body, float3(0.55, 0.72, 1), 0.28);
	else if (thw > 11.5 && thw < 12.5) body = lerp(body, float3(0.72, 0.62, 0.95), 0.22);
	else if (thw > 12.5 && thw < 13.5) body = lerp(body, float3(1, 0.88, 0.62), 0.18);
	else if (thw > 13.5 && thw < 14.5) body = lerp(body, float3(0.82, 0.9, 0.98), 0.45);
	else if (thw > 14.5 && thw < 15.5) body = lerp(body, float3(1, 0.94, 0.72), 0.28);
	else if (thw > 15.5) body = lerp(body, float3(1, 0.72, 0.84), 0.32);
	body += float3(1, 1, 1) * band * 0.26;
	body += float3(0.86, 0.95, 1) * braid * 0.2;
	body += float3(0.78, 0.9, 1) * sheet * 0.1;
	float mist = fromSky ? saturate(0.05 + i.uv.y * 0.22) : saturate(0.16 - max(i.w.y, 0.0) * 0.02);
	body = lerp(body, float3(0.94, 0.97, 1), mist * 0.12);
	float splash = fromSky * saturate((i.uv.y - 0.76) * 8.0);
	float lip = (1.0 - fromSky) * saturate((0.16 - i.uv.y) * 8.0);
	float land = (1.0 - fromSky) * saturate((i.uv.y - 0.88) * 9.0);
	body = lerp(body, float3(0.96, 0.99, 1), max(splash, max(lip, land)) * 0.5);
	float3 vn = normalize(i.n);
	float fr = pow(1.0 - saturate(dot(vn, normalize(Eye.xyz - i.w))), 2.6);
	body += float3(0.88, 0.95, 1) * fr * 0.2;
	if (Q.x > 2.5) {
		float spark = Sparkle(i.w.xz + i.w.y, t * (1.0 + g * 0.8), 14.0, 0.965);
		body += float3(1, 1, 1) * spark * (0.08 + (splash + lip + land) * 0.22);
	}
	float cut = fromSky ? saturate((0.98 - i.uv.y) * 16.0) : 1.0;
	float a = saturate(alpha * (0.26 + streak * 0.20 + braid * 0.05 + (splash + lip) * 0.10) * cut);
	return Emit(float4(GhostCol(FogAt(body, i.w)), a), i.w);
}

float StageTier()
{
	if (Q.x > 3.5 && Q.x < 4.5) return 0;
	if (Q.x < 0.5) return 1;
	if (Q.x < 1.5) return 2;
	if (Q.x < 2.5) return 3;
	if (Q.x < 3.5) return 4;
	if (Q.x < 5.5) return 5;
	return 6;
}

float ThemeWet(float theme)
{
	if (theme < 0.5) return 0.14;
	if (theme < 1.5) return 0.24;
	if (theme < 2.5) return 0.11;
	if (theme < 3.5) return 0.62;
	if (theme < 4.5) return 0.16;
	if (theme < 5.5) return 0.30;
	if (theme < 6.5) return 0.50;
	if (theme < 7.5) return 0.34;
	if (theme < 8.5) return 0.78;
	if (theme < 9.5) return 0.70;
	if (theme < 10.5) return 0.08;
	if (theme < 11.5) return 0.22;
	if (theme < 12.5) return 0.30;
	return 0.20;
}

float3 SphereLookup(float3 r)
{
	float m = 2.0 * sqrt(max(r.x * r.x + r.y * r.y + (r.z + 1.0) * (r.z + 1.0), 1e-5));
	return SphereMap.SampleLevel(CL, r.xy / m + 0.5, 0).rgb;
}

float RainFilm()
{
	float w = Wx.x;
	if (w > 0.5 && w < 1.5) return 1.0;
	if (w > 4.5 && w < 5.5) return 1.0;
	return 0.0;
}

float FrostFilm()
{
	float w = Wx.x;
	if (w > 1.5 && w < 2.5) return 1.0;
	if (w > 6.5 && w < 7.5) return 0.7;
	return 0.0;
}

// 上を向いた面ほど映す。雪と氷は素地、雨は濡れた面を常に、沼や磨いた石もそれぞれの強さ。
float FloorGloss(float theme, float face, float2 xz)
{
	float g = 0.12;
	if (theme < 0.5) g = 0.14;
	else if (theme < 1.5) g = 0.22;
	else if (theme < 2.5) g = 0.16;
	else if (theme < 3.5) {
		float ice = smoothstep(0.48, 0.74, fbm2(xz * 0.33 + 1.7));
		g = lerp(0.52, 0.94, ice);
	} else if (theme < 4.5) g = 0.06;
	else if (theme < 5.5) g = 0.04;
	else if (theme < 6.5) {
		float pud = smoothstep(0.42, 0.72, fbm2(xz * 0.55));
		g = lerp(0.18, 0.64, pud);
	} else if (theme < 7.5) g = 0.28;
	else if (theme < 8.5) g = 0.6;
	else if (theme < 9.5) g = 0.48;
	else if (theme < 10.5) g = 0.26;
	else if (theme < 11.5) g = 0.46;
	else if (theme < 12.5) g = 0.52;
	else if (theme < 13.5) g = 0.24;
	else if (theme < 14.5) g = 0.92;
	else if (theme < 15.5) g = 0.34;
	else g = 0.3;
	float rain = RainFilm();
	if (rain > 0.0 && !(theme > 4.5 && theme < 5.5)) {
		float pud = smoothstep(0.34, 0.7, fbm2(xz * 0.62 + 2.4));
		g = max(g, lerp(0.5, 0.84, pud));
	}
	float frost = FrostFilm();
	if (frost > 0.0 && !(theme > 4.5 && theme < 5.5)) {
		float sheet = smoothstep(0.34, 0.68, fbm2(xz * 0.48 + 4.0));
		g = max(g, lerp(0.36, 0.8, sheet) * frost);
	}
	if (theme > 3.5 && theme < 4.5 && rain < 0.5 && frost < 0.5) g = 0.05;
	if (theme > 13.5 && theme < 14.5) return lerp(0.9, 1.0, saturate(face));
	if (theme > 14.5 && theme < 15.5) return lerp(0.78, 0.96, saturate(face * 0.4 + 0.6));
	return g * lerp(0.2, 1.0, saturate(face));
}

// 標準から環境キューブ。軽量と超軽量はサンプルしない。
bool ReflectMap(float3 n, float3 v, float rough, out float3 env)
{
	float tier = StageTier();
	if (tier < 1.5) { env = 0; return false; }
	n = normalize(n);
	float3 r = reflect(-v, n);
	float mip = saturate(rough) * (tier > 4.5 ? 2.6 : (tier > 2.5 ? 3.6 : 4.6));
	env = EnvMap.SampleLevel(CL, r, mip).rgb;
	if (tier < 3.5)
		env = lerp(SphereLookup(r), env, tier < 2.5 ? 0.74 : 0.88);
	return true;
}

void ApplyReflect(inout float3 col, float3 n, float3 v, float3 w, float rough, float gloss)
{
	float mirror = (FogColor.a > 13.5 && FogColor.a < 14.5) ? 1.0 : 0.0;
	if (gloss < 0.04 && mirror < 0.5) return;
	n = normalize(n);
	float3 env = 0;
	bool got = ReflectMap(n, v, mirror > 0.5 ? min(rough, 0.06) : rough, env);
	if (!got && ReflectInfo.x < 0.5) return;
	if (ReflectInfo.x > 0.5) {
		float3 p = w;
		p.y = ReflectInfo.y;
		float3 rdir = reflect(-v, n);
		p.xz += rdir.xz * (1.0 - saturate(n.y)) * mirror * 2.4;
		float4 rp = mul(float4(p, 1), ReflectVP);
		if (rp.w > 0.001) {
			float2 uv = rp.xy / rp.w * float2(0.5, -0.5) + 0.5;
			float2 box = saturate(min(uv, 1.0 - uv) * 8.0);
			float keep = min(box.x, box.y);
			if (keep > 0.02) {
				float3 hit;
				float b = ReflectInfo.w;
				if (b > 0.00005 && mirror < 0.5) {
					hit = LiveRef.SampleLevel(CL, uv, 0).rgb;
					hit += LiveRef.SampleLevel(CL, uv + float2(b, 0), 0).rgb;
					hit += LiveRef.SampleLevel(CL, uv - float2(b, 0), 0).rgb;
					hit += LiveRef.SampleLevel(CL, uv + float2(0, b), 0).rgb;
					hit += LiveRef.SampleLevel(CL, uv - float2(0, b), 0).rgb;
					hit *= 0.2;
				} else hit = LiveRef.SampleLevel(CL, uv, 0).rgb;
				if (mirror > 0.5) {
					float2 uv2 = float2(1.0 - uv.y, uv.x);
					float2 box2 = saturate(min(uv2, 1.0 - uv2) * 6.0);
					float keep2 = min(box2.x, box2.y);
					if (keep2 > 0.02) hit = lerp(hit, LiveRef.SampleLevel(CL, uv2, 0).rgb, 0.34 * keep2);
				}
				env = lerp(env, hit, mirror > 0.5 ? 1.0 : keep);
				got = true;
			}
		}
	}
	if (!got) return;
	float fres = pow(1.0 - saturate(dot(n, v)), 2.1);
	float facing = 0.4;
	float cap = lerp(0.46, 0.62, saturate(gloss));
	if (mirror > 0.5) { facing = lerp(0.92, 0.98, saturate(n.y)); cap = 0.98; }
	else if (ReflectInfo.x > 0.5) {
		if (Q.x > 5.5) { facing = 0.9; cap = lerp(0.74, 0.88, saturate(gloss)); }
		else if (Q.x > 4.5) { facing = 0.82; cap = lerp(0.64, 0.78, saturate(gloss)); }
		else if (Q.x > 2.5) { facing = 0.76; cap = lerp(0.56, 0.72, saturate(gloss)); }
		else { facing = 0.68; cap = lerp(0.5, 0.66, saturate(gloss)); }
	}
	float amt = min(max(gloss, mirror * 0.94) * lerp(facing, 0.98, fres), cap);
	col = lerp(col, env, amt);
}

GOut PSWater(PSIn i)
{
	float veilEdge = VeilClip(i.w);
	bool isFloodOcean = (Flood.y > 0.5 && i.n.y > 0.5 && abs(i.w.y - Flood.x) < 0.45);
	if (!isFloodOcean) BeginLiquidGhost(i.pos, i.w, i.n.y);
	else sGhost = 0.0;
	if (ReflectInfo.z > 0.5 && ReflectInfo.z < 1.5 && i.n.y > 0.45) discard;
	float3 v = normalize(Eye.xyz - i.w);
	float4 tx = Tex.Sample(SL, i.uv);
	float3 albedo = tx.rgb * i.c.rgb * Tint.rgb;
	{
		float4 wph = Photo.Sample(SL, float3(i.uv * 3.0, 34));
		if (wph.a > 0.5) albedo = lerp(albedo, wph.rgb, 0.28);
	}
	float alpha = Tint.a;
	float t = Eye.w;
	float thw = FogColor.a;
	if (i.n.y < 0.35)
		return FallSheet(i, thw, albedo, alpha);
	float amp = WaveAmp(thw) * (isFloodOcean ? 1.35 : 1.0);
	float2 flow = isFloodOcean ? float2(0.18, 0.07) : (i.c.rg * 2.0 - 1.0);
	float rush = isFloodOcean ? 0.18 : saturate(i.c.b * 1.35);
	float spd = lerp(0.45, 2.6, rush);
	float2 xz = i.w.xz - flow * t * spd;
	float h;
	float2 dh;
	WaterWave(xz, t, amp * (1.0 + rush * 0.85), h, dh);
	float2 rdh;
	RippleH(i.w.xz, t, rdh);
	dh += rdh;
	h += dot(rdh, rdh) * 0.15;
	float3 wn = DetailN(normalize(float3(-dh.x, 1, -dh.y)), i.w);
	{
		float3 wnm = Photo.Sample(SL, float3(xz * 0.42 + float2(t * 0.03, t * 0.01), 35)).rgb * 2 - 1;
		wn = normalize(wn + float3(wnm.x, 0, -wnm.y) * 0.55);
	}
	// 水中カメラから頭上の水面を見上げた場合: スネルの窓＋全反射の水中天井
	if (isFloodOcean && Eye.y < Flood.x - 0.02) {
		float3 wnU = -wn;
		float ndvU = saturate(dot(wnU, v));
		float snell = smoothstep(0.48, 0.72, ndvU);
		float3 L = normalize(LightDir.xyz);
		float3 sunW = SunTint();
		float causU = CausAt(i.w.xz * 0.75, t * 1.1);
		float3 skyWin = lerp(SkyAmb.rgb * 1.28, sunW * 1.45, pow(saturate(dot(-v, L)), 5.0) * 0.62);
		skyWin += float3(0.62, 0.94, 1.0) * causU * 0.42;
		float crestU = smoothstep(amp * 0.45, amp * 1.3, h);
		float3 tirSea = lerp(float3(0.04, 0.22, 0.38), float3(0.18, 0.58, 0.82), saturate(causU * 0.55 + crestU * 0.45));
		tirSea += sunW * pow(saturate(dot(wnU, normalize(-L + v))), 36.0) * 0.55;
		float3 uCol = lerp(tirSea, skyWin, snell);
		float uAlpha = lerp(0.86, 0.34, snell);
		return Emit(float4(FogAt(uCol, i.w), uAlpha), i.w);
	}
	float ndv = saturate(dot(wn, v));
	float fr = pow(1. - ndv, 4.);
	float crest = smoothstep(amp * 0.55, amp * 1.35, h);
	float3 deep = albedo * 0.38;
	float3 shallow = albedo * 1.15;
	float3 col = lerp(deep, shallow, saturate(h / max(amp, 1e-3) * 0.5 + 0.5));
	float3 skyRef = lerp(FogColor.rgb, SkyAmb.rgb, 0.75);
	col = lerp(col, skyRef, fr * 0.62);
	float3 L = normalize(LightDir.xyz);
	float3 H = normalize(L + v);
	float3 sunW = SunTint();
	float sp = pow(saturate(dot(wn, H)), thw > 2.5 && thw < 3.5 ? 140. : 52.) * saturate(dot(wn, L) * 0.85 + 0.15);
	float spWide = pow(saturate(dot(wn, H)), 14.0) * saturate(dot(wn, L) * 0.7 + 0.3);
	float specK = QLerp(QRank(), 0.72, 1.0, 1.0, 1.15, 1.4, 1.6, 1.85, 1.85);
	col += sunW * sp * (thw > 2.5 && thw < 3.5 ? 1.6 : 0.95) * specK;
	col += sunW * spWide * (0.10 + fr * 0.16);
	if (StageTier() < 1.5) {
		float3 senv = SphereLookup(reflect(-v, wn));
		col = lerp(col, senv, (0.20 + fr * 0.42));
	} else {
		ApplyReflect(col, wn, v, i.w, 0.05, 0.96);
	}
	if (RainFilm() > 0.5) {
		float2 wdr = (AirMain() + AirBreeze()) * 0.28;
		float2 rg = i.w.xz * 2.8 - wdr * t;
		float2 rc = floor(rg);
		float ph = frac(t * 1.25 + hash21(rc));
		float ring = exp(-abs(length(frac(rg) - 0.5) - ph * 0.45) * 30.0) * (1.0 - ph) * step(0.32, hash21(rc + 7.1));
		float2 rg2 = i.w.xz * 4.4 - wdr * (t * 1.4) + 3.1;
		float2 rc2 = floor(rg2);
		float ph2 = frac(t * 1.65 + hash21(rc2));
		float ring2 = exp(-abs(length(frac(rg2) - 0.5) - ph2 * 0.42) * 34.0) * (1.0 - ph2) * step(0.45, hash21(rc2 + 2.3));
		col += float3(0.84, 0.94, 1.0) * (ring * 0.44 + ring2 * 0.28);
	}
	col = lerp(col, float3(0.9, 0.95, 0.98), crest * (thw > 5.5 && thw < 6.5 ? 0.15 : 0.42));
	float caus = CausAt(i.w.xz, t);
	col += albedo * caus * 0.22;
	float wrap = saturate(dot(wn, L) * 0.35 + 0.65);
	col += albedo * float3(0.15, 0.45, 0.55) * wrap * (1.0 - ndv) * 0.18;
	if (Q.x > 2.5) {
		float cap = fbm2(i.w.xz * 9.5 + t * 0.55);
		col += float3(0.85, 0.95, 1) * pow(cap, 4) * crest * 0.16;
		col += float3(1, 1, 1) * Sparkle(i.w.xz, t, 36.0, 0.96) * crest * 0.2;
	}
	float see = 0.16;
	if (thw > 2.5 && thw < 3.5) { col = lerp(col, float3(0.82, 0.92, 1), 0.28); see = 0.12; }
	else if (thw > 0.5 && thw < 1.5) { col = lerp(col, albedo * float3(0.95, 0.72, 0.45), 0.22); see = 0.34; }
	else if (thw > 1.5 && thw < 2.5) { col *= float3(0.82, 0.96, 0.78); see = 0.26; }
	else if (thw > 3.5 && thw < 4.5) { col = lerp(col, albedo * float3(0.7, 0.9, 0.88), 0.18); see = 0.2; }
	else if (thw > 4.5 && thw < 5.5) { col = lerp(col, albedo * float3(0.55, 0.32, 0.22), 0.3); see = 0.4; }
	else if (thw > 5.5 && thw < 6.5) { col = lerp(col, albedo * float3(0.45, 0.62, 0.38), 0.35); see = 0.42; }
	else if (thw > 8.5 && thw < 9.5) {
		float boil = pow(saturate(sin(i.w.z * 2.4 - t * 3.4) * 0.5 + 0.5), 2);
		col = lerp(col, float3(0.9, 0.97, 1), boil * 0.45);
		col += float3(1, 1, 1) * crest * 0.18;
		see = 0.26;
	} else if (thw > 7.5 && thw < 8.5) {
		col = lerp(col, float3(0.04, 0.22, 0.32), 0.35);
		col += float3(0.45, 0.85, 1) * caus * 0.22;
		float bio = Sparkle(i.w.xz, t, 8.0, 0.91);
		col += float3(0.2, 0.9, 0.75) * bio * 0.16;
		see = 0.42;
	} else if (thw > 12.5 && thw < 13.5) {
		col = lerp(col, float3(0.55, 0.62, 0.82), 0.18);
		col += float3(1, 0.82, 0.45) * caus * 0.08;
		see = 0.28;
	} else if (thw > 13.5 && thw < 14.5) {
		col = lerp(col, float3(0.72, 0.8, 0.88), 0.55);
		col += float3(0.85, 0.92, 1) * (0.15 + caus * 0.2);
		see = 0.12;
	} else if (thw > 14.5 && thw < 15.5) {
		col = lerp(col, float3(1, 0.92, 0.7), 0.22);
		col += float3(1, 0.95, 0.75) * caus * 0.16;
		see = 0.34;
	} else if (thw > 15.5) {
		col = lerp(col, float3(1, 0.7, 0.84), 0.2);
		col += float3(1, 0.85, 0.95) * caus * 0.12;
		see = 0.3;
	} else if (thw > 9.5 && thw < 10.5) {
		col = lerp(col, float3(0.28, 0.38, 0.62), 0.28);
		col += float3(0.7, 0.82, 1) * fr * 0.32;
		see = 0.38;
	} else if (thw > 6.5) { col = lerp(col, SkyAmb.rgb, fr * 0.22); see = 0.38; }
	if (rush > 0.28) {
		float streak = pow(saturate(sin(dot(i.w.xz, flow) * 10.5 - t * spd * 7.2) * 0.5 + 0.5), 2.4);
		float foam = pow(saturate(sin(dot(i.w.xz, float2(-flow.y, flow.x)) * 6.0 + t * 3.1) * 0.5 + 0.5), 4);
		col = lerp(col, float3(0.82, 0.93, 1), streak * rush * 0.72);
		col += float3(1, 1, 1) * foam * rush * 0.35;
		see = lerp(see, 0.16, rush * 0.55);
	}
	{
		float thick = saturate(0.55 - h / max(amp, 1e-3));
		col = lerp(col, col * float3(0.4, 0.58, 0.7), thick * (0.32 + fr * 0.38));
		col += albedo * pow(saturate(1.0 - fr), 1.6) * thick * 0.1;
		float lip = pow(fr, 0.7);
		col += float3(0.84, 0.94, 1.0) * lip * 0.07;
	}
	if (i.c.r > 0.82 && i.c.g > 0.88) {
		float2 iceXz = i.w.xz;
		float c1 = saturate(1.0 - abs(frac(iceXz.x * 2.7 + iceXz.y * 0.85) - 0.5) * 16.0);
		float c2 = saturate(1.0 - abs(frac(iceXz.y * 3.2 - iceXz.x * 1.35) - 0.5) * 22.0);
		float crack = max(c1, c2);
		float3 ice = lerp(albedo * float3(0.78, 0.9, 1.0), float3(0.9, 0.96, 1.0), fr * 0.7);
		ice = lerp(ice, float3(0.1, 0.16, 0.22), crack * 0.75);
		ice += float3(0.72, 0.88, 1.0) * sp * 1.15;
		col = ice;
		see = lerp(0.2, 0.62, crack);
	}
	if (isFloodOcean) {
		// 盤面上(i.c.a < 0.75)は水中のキャラ・敵・マス目が鮮明に透ける屈折水面、外洋・奈落上(i.c.a -> 1)は水平線へ続く深い海原
		float openSea = smoothstep(0.62, 0.96, i.c.a);
		float camDist = length(Eye.xyz - i.w);
		float farSea = smoothstep(42.0, 165.0, camDist);
		float deepK = max(openSea, farSea);
		float3 openCol = lerp(float3(0.05, 0.24, 0.42), float3(0.14, 0.50, 0.72), saturate(h / max(amp, 1e-3) * 0.5 + 0.5));
		openCol = lerp(openCol, skyRef, fr * 0.74);
		openCol += sunW * sp * 1.15 * specK + float3(0.90, 0.97, 1.0) * crest * 0.36;
		col = lerp(col, openCol, deepK * 0.72);
		float clearAlpha = lerp(0.24, 0.64, fr);
		float oceanAlpha = lerp(0.88, 0.98, max(fr, farSea));
		float outAlpha = lerp(clearAlpha, oceanAlpha, deepK);
		col = lerp(col, float3(1.0, 0.84, 0.44), veilEdge * 0.85);
		return Emit(float4(FogAt(col, i.w), outAlpha), i.w);
	}
	col = lerp(col, float3(1.0, 0.84, 0.44), veilEdge * 0.85);
	return Emit(float4(GhostCol(FogAt(col, i.w)), FadeA(lerp(see, 0.78, fr) * alpha)), i.w);
}

float3 LavaColor(float2 xz, float t, float3 v)
{
	float2 vg = VoronoiGap(xz * 0.72 + float2(t * 0.06, t * 0.02));
	float crack = 1 - smoothstep(0.015, 0.11, vg.y);
	float pulse = 0.82 + 0.18 * sin(t * 2.2 + vg.x * 9);
	float crust = smoothstep(0.08, 0.22, vg.y);
	float3 hot = lerp(float3(1, 0.72, 0.18), float3(1, 0.22, 0.02), saturate(vg.y * 8));
	float3 col = lerp(float3(0.12, 0.035, 0.02), hot * (1.5 * pulse), crack);
	col = lerp(col, float3(0.08, 0.04, 0.03), crust * 0.55);
	float3 H = normalize(normalize(LightDir.xyz) + v);
	col += hot * pow(saturate(dot(float3(0, 1, 0), H)), 16) * crack * 0.35;
	float bubble = pow(saturate(sin(vg.x * 18.0 - t * 3.4) * 0.5 + 0.5), 8) * crack;
	col += float3(1, 0.85, 0.35) * bubble * 0.45;
	if (Q.x > 2.5) {
		float ember = Sparkle(xz, t, 12.0, 0.93);
		col += float3(1, 0.4, 0.05) * ember * 0.22;
		col += float3(1, 0.15, 0.02) * pow(1.0 - saturate(dot(float3(0, 1, 0), v)), 3) * crack * 0.18;
	}
	return col;
}

GOut LavaFall(PSIn i)
{
	float t = Eye.w;
	float g = GustAmt();
	float u = i.uv.x;
	float v = i.uv.y;
	float rope = pow(saturate(sin(u * 14.0 + i.w.y * 0.28 - t * 0.48) * 0.5 + 0.5), 1.25);
	float drip = pow(saturate(sin(u * 7.5 - t * 0.22 + i.w.y * 0.16) * 0.5 + 0.5), 3.4);
	float blob = exp(-pow(frac(v * 1.8 - t * 0.16 + u * 2.4) - 0.62, 2) * 28.0);
	float sag = saturate(v * 1.08);
	float3 hot = lerp(float3(0.42, 0.06, 0.01), float3(1.0, 0.42, 0.04), rope);
	hot = lerp(hot, float3(1.0, 0.78, 0.18), drip * 0.62);
	hot += float3(1.0, 0.32, 0.02) * blob * 0.85;
	hot += float3(1.0, 0.18, 0.01) * g * sag * 0.12;
	float edge = saturate(abs(u - 0.5) * 2.05);
	hot = lerp(hot, float3(0.16, 0.04, 0.015), edge * 0.5);
	float3 vn = normalize(i.n);
	float fr = pow(1.0 - saturate(dot(vn, normalize(Eye.xyz - i.w))), 2.2);
	hot += float3(1, 0.55, 0.12) * fr * 0.22;
	hot += float3(1.0, 0.62, 0.14) * pow(saturate(1.0 - edge), 2.2) * rope * 0.18;
	float a = saturate((0.88 + rope * 0.18) * (0.62 + sag * 0.38) * (1.0 - edge * 0.22));
	return Emit(float4(GhostCol(FogAt(hot, i.w)), GhostA(a)), i.w);
}

GOut PSLava(PSIn i)
{
	BeginLiquidGhost(i.pos, i.w, i.n.y);
	if (ReflectInfo.z > 0.5 && ReflectInfo.z < 1.5 && i.n.y > 0.72) discard;
	float3 v = normalize(Eye.xyz - i.w);
	float t = Eye.w;
	if (i.n.y < 0.35)
		return LavaFall(i);
	float3 col = LavaColor(i.w.xz, t, v);
	{
		float4 lph = Photo.Sample(SL, float3(i.w.xz * 0.35, 36));
		if (lph.a > 0.5) col = lerp(col, lph.rgb * float3(1.45, 0.72, 0.32), 0.55);
		float3 lnm = Photo.Sample(SL, float3(i.w.xz * 0.35, 37)).rgb * 2 - 1;
		col *= lerp(0.78, 1.18, saturate(lnm.z * 0.5 + 0.5));
	}
	[branch] if (ReflectInfo.z < 0.5) {
		if (Q.x > 4.5) {
			float2 o = (Q.x > 5.5) ? float2(0.03, 0.014) : float2(0.04, 0.018);
			col += LavaColor(i.w.xz + o, t, v);
			col += LavaColor(i.w.xz - o, t, v);
			col += LavaColor(i.w.xz + float2(-o.y, o.x), t, v);
			col += LavaColor(i.w.xz + float2(o.y, -o.x), t, v);
			if (Q.x > 5.5) {
				col += LavaColor(i.w.xz + o * 2.2, t, v);
				col += LavaColor(i.w.xz - o * 2.2, t, v);
				col *= 1. / 7.;
			} else col *= 0.2;
		} else if (Q.x < 3.5) {
			float2 o = float2(0.045, 0.02);
			col += LavaColor(i.w.xz + o, t, v);
			col += LavaColor(i.w.xz - o, t, v);
			col += LavaColor(i.w.xz + float2(-o.y, o.x), t, v);
			col *= 0.25;
		}
	}
	float2 flow = i.c.rg * 2.0 - 1.0;
	float rush = saturate(i.c.b);
	float streak = pow(saturate(sin(dot(i.w.xz, flow) * 4.2 - t * lerp(0.4, 1.6, rush)) * 0.5 + 0.5), 2);
	col = lerp(col, float3(1, 0.42, 0.05), streak * (0.18 + rush * 0.45));
	float2 rdh;
	float rh = RippleH(i.w.xz, t, rdh);
	col += float3(1, 0.55, 0.08) * saturate(abs(rh) * 28.0);
	ApplyReflect(col, float3(0, 1, 0), v, i.w, 0.62, 0.12);
	{
		float2 vg2 = VoronoiGap(i.w.xz * 2.1 - float2(t * 0.05, t * 0.02));
		float vein = 1.0 - smoothstep(0.012, 0.07, vg2.y);
		float crust2 = smoothstep(0.08, 0.22, vg2.y);
		col = lerp(col, col * float3(0.55, 0.3, 0.16), crust2 * 0.32);
		col += float3(1.0, 0.48, 0.06) * vein * (0.26 + 0.12 * sin(t * 2.4 + vg2.x * 8.0));
	}
	if (Q.x > 1.5) {
		float heat = pow(0.5 + 0.5 * sin(i.w.x * 3.2 + t * 1.6) * sin(i.w.z * 2.7 - t * 1.1), 2);
		col += float3(1, 0.25, 0.02) * heat * 0.08;
	}
	return Emit(float4(GhostCol(col), GhostA(1)), i.w);
}

// 14マップそれぞれの地表エフェクト。キャラと移動マスは別で描くので、地面の上はある程度重なってもよい。
void GroundSurfaceLayer(float theme, float3 w, float3 n, float cliff, float t, float gust, inout float3 albedo, inout float3 nLit, inout float rough, inout float3 glow)
{
	float up = saturate((n.y - 0.55) * 3.0) * (1.0 - cliff);
	if (up < 0.02) return;
	float2 xz = w.xz;
	[branch] if (theme < 0.5) {
		float2 windP = xz * float2(0.55, 0.22) - float2(t * (1.6 + gust * 1.4), t * 0.35);
		float wave = fbm3(windP) * fbm3(windP * 2.1 + 3.7);
		float2 bladeG = xz * 18.0 + Curl2(xz * 0.9 - t * 0.4) * 1.6;
		float blade = smoothstep(0.58, 0.88, fbm3(bladeG));
		float2 petG = xz * 2.8 - float2(t * 0.9, t * 0.25);
		float2 petC = floor(petG);
		float2 petF = frac(petG) - 0.5 - (hash22(petC) - 0.5) * 0.45;
		float petal = smoothstep(0.11, 0.02, length(petF)) * step(0.82, hash21(petC));
		albedo = lerp(albedo, float3(0.46, 0.72, 0.26), blade * up * 0.38);
		albedo = lerp(albedo, float3(0.78, 0.92, 0.48), smoothstep(0.28, 0.62, wave) * up * 0.42);
		albedo = lerp(albedo, float3(1.0, 0.92, 0.58), petal * up * 0.65);
		glow += float3(0.65, 0.88, 0.32) * smoothstep(0.38, 0.72, wave) * up * 0.22;
		glow += float3(1.0, 0.95, 0.62) * petal * up * 0.38;
	} else if (theme < 1.5) {
		float2 dp = xz * float2(0.48, 0.95) - float2(t * (1.2 + gust * 1.1), t * 0.28);
		float3 c = float3(fbm2(dp), fbm2(dp * 2.3 + 5.1), fbm2(xz * 6.5 - t * 2.2));
		float devil = smoothstep(0.42, 0.78, c.x * 0.65 + c.y * 0.55);
		float2 v = VoronoiGap(xz * 3.4);
		float crack = 1.0 - smoothstep(0.015, 0.055, v.y);
		albedo = lerp(albedo, float3(0.32, 0.18, 0.1), crack * up * 0.55);
		albedo = lerp(albedo, float3(0.92, 0.64, 0.38), devil * up * 0.52);
		glow += float3(1.0, 0.66, 0.32) * devil * (0.28 + c.z * 0.24) * up;
	} else if (theme < 2.5) {
		float2 rootV = VoronoiGap(xz * 1.35 + Curl2(xz * 0.4) * 0.35);
		float root = 1.0 - smoothstep(0.03, 0.11, rootV.y);
		float2 canP = xz * 0.72 + float2(sin(t * 0.35) * 0.4, cos(t * 0.28) * 0.4);
		float sunPatch = pow(saturate(fbm3(canP) * 1.35 - 0.25), 2.2);
		float2 spG = xz * 3.6 + float2(sin(t * 0.4 + xz.y), cos(t * 0.35 - xz.x)) * 0.35;
		float2 spC = floor(spG);
		float spore = smoothstep(0.14, 0.02, length(frac(spG) - 0.5 - (hash22(spC) - 0.5) * 0.4)) * step(0.76, hash21(spC));
		albedo = lerp(albedo, float3(0.18, 0.34, 0.14), root * up * 0.55);
		albedo = lerp(albedo, float3(0.58, 0.84, 0.34), sunPatch * up * 0.38);
		glow += float3(0.82, 1.0, 0.42) * sunPatch * up * 0.28;
		glow += float3(0.55, 1.0, 0.48) * spore * up * 0.52;
	} else if (theme < 3.5) {
		float2 sp = xz * float2(0.85, 0.32) - float2(t * (1.8 + gust * 1.6), t * 0.4);
		float spindrift = smoothstep(0.38, 0.76, fbm2(sp) * 0.65 + fbm2(sp * 2.7) * 0.5);
		float2 v1 = VoronoiGap(xz * 1.8);
		float2 v2 = VoronoiGap(xz * 4.2 + 2.3);
		float fracLine = (1.0 - smoothstep(0.01, 0.045, v1.y)) + (1.0 - smoothstep(0.012, 0.05, v2.y)) * 0.6;
		albedo = lerp(albedo, float3(0.52, 0.78, 0.96), saturate(fracLine) * up * 0.48);
		albedo = lerp(albedo, float3(0.96, 0.98, 1.0), spindrift * up * 0.54);
		rough = lerp(rough, 0.06, saturate(fracLine * 0.5) * up);
		glow += float3(0.78, 0.92, 1.0) * (spindrift * 0.26 + saturate(fracLine) * 0.22) * up;
	} else if (theme < 4.5) {
		float2 rp = xz * float2(6.2, 1.4) + sin(xz.yx * 1.8) * 0.65;
		float ridge = 0.5 + 0.5 * sin(rp.x - t * 0.8 + fbm2(xz * 2.0) * 3.0);
		float2 streamP = xz * float2(0.55, 2.2) - float2(t * (2.4 + gust * 1.8), t * 0.4);
		float stream = smoothstep(0.42, 0.78, fbm2(streamP) * 0.7 + fbm2(streamP * 2.4) * 0.45);
		albedo = lerp(albedo, float3(0.96, 0.78, 0.46), ridge * up * 0.34);
		albedo = lerp(albedo, float3(1.0, 0.88, 0.58), stream * up * 0.52);
		nLit = normalize(nLit + float3(cos(rp.x) * 0.22, 0, sin(rp.x) * 0.08) * up);
		glow += float3(1.0, 0.8, 0.38) * stream * up * 0.26;
	} else if (theme < 5.5) {
		float2 v1 = VoronoiGap(xz * 1.15 + Curl2(xz * 0.35) * 0.25);
		float2 v2 = VoronoiGap(xz * 2.8 - float2(t * 0.04, 0));
		float magma = (1.0 - smoothstep(0.018, 0.085, v1.y)) + (1.0 - smoothstep(0.015, 0.06, v2.y)) * 0.55;
		float ash = smoothstep(0.36, 0.74, fbm2(xz * 0.9 - float2(t * 0.45, t * 0.22)));
		float throb = 0.72 + 0.28 * sin(t * 2.6 + v1.x * 8.0);
		albedo = lerp(albedo, float3(0.12, 0.09, 0.08), ash * up * 0.58);
		albedo = lerp(albedo, float3(1.0, 0.32, 0.04), saturate(magma) * up * 0.62);
		glow += float3(1.0, 0.36, 0.04) * saturate(magma) * throb * up * 0.78;
	} else if (theme < 6.5) {
		float2 mp = xz * 0.68 + Curl2(xz * 0.4 + t * 0.08) * 0.85;
		float miasma = smoothstep(0.34, 0.72, fbm2(mp + float2(t * 0.22, -t * 0.14)));
		float2 rg = xz * 2.4;
		float2 rc = floor(rg);
		float2 rf = frac(rg) - 0.5 - (hash22(rc) - 0.5) * 0.35;
		float ph = frac(t * 0.45 + hash21(rc));
		float ring = exp(-abs(length(rf) - ph * 0.42) * 28.0) * (1.0 - ph) * step(0.58, hash21(rc + 4.1));
		albedo = lerp(albedo, float3(0.24, 0.44, 0.18), miasma * up * 0.52);
		rough = lerp(rough, 0.08, miasma * up * 0.6);
		glow += float3(0.38, 0.92, 0.28) * (miasma * 0.26 + ring * 0.85) * up;
	} else if (theme < 7.5) {
		float2 tile = frac(xz) - 0.5;
		float2 tid = floor(xz);
		float th = hash21(tid);
		float r = length(tile);
		float circ = exp(-abs(r - 0.36) * 42.0) + exp(-abs(r - 0.22) * 48.0) * 0.7;
		float spoke = exp(-abs( sin(atan2(tile.y, tile.x) * 4.0 + th * 6.0) ) * 16.0) * step(r, 0.36);
		float sigil = saturate(circ + spoke * 0.65) * step(0.62, th) * (0.55 + 0.45 * sin(t * 1.8 + th * 12.0));
		float dust = smoothstep(0.42, 0.76, fbm3(xz * 0.85 + float2(t * 0.18, -t * 0.12)));
		albedo = lerp(albedo, float3(0.52, 0.78, 1.0), sigil * up * 0.48);
		glow += float3(0.42, 0.76, 1.0) * sigil * up * 0.72;
		glow += float3(0.55, 0.7, 0.95) * dust * up * 0.18;
	} else if (theme < 8.5) {
		float c1 = CausAt(xz * 1.35 + Curl2(xz * 0.5 + t * 0.1) * 0.35, t * 1.2);
		float c2 = CausAt(xz * 2.6 - float2(t * 0.18, t * 0.11), t * 0.85);
		float net = saturate(c1 * 0.7 + c2 * 0.55);
		float2 bg = xz * 3.8 + float2(sin(t * 0.6 + xz.y), cos(t * 0.5 - xz.x)) * 0.25;
		float2 bc = floor(bg);
		float bio = smoothstep(0.12, 0.015, length(frac(bg) - 0.5 - (hash22(bc) - 0.5) * 0.4)) * step(0.68, hash21(bc));
		albedo = lerp(albedo, float3(0.28, 0.78, 0.95), net * up * 0.45);
		glow += float3(0.24, 0.82, 1.0) * net * up * 0.42;
		glow += float3(0.15, 1.0, 0.78) * bio * (0.6 + 0.4 * sin(t * 3.0 + hash21(bc) * 20.0)) * up * 0.65;
	} else if (theme < 9.5) {
		float2 sp = xz * float2(1.4, 0.65) - float2(0, t * 1.8);
		float mist = smoothstep(0.32, 0.72, fbm2(sp) * 0.65 + fbm3(sp * 2.4 + 1.9) * 0.5);
		float streak = pow(0.5 + 0.5 * sin(xz.x * 7.0 - t * 3.4), 6.0);
		float2 rg = xz * 3.2;
		float2 rc = floor(rg);
		float ph = frac(t * 0.85 + hash21(rc));
		float ring = exp(-abs(length(frac(rg) - 0.5) - ph * 0.44) * 32.0) * (1.0 - ph);
		float ph2 = frac(t * 1.15 + hash21(rc + 2.0));
		float ring2 = exp(-abs(length(frac(rg * 1.65) - 0.5) - ph2 * 0.36) * 26.0) * (1.0 - ph2);
		albedo = lerp(albedo, float3(0.86, 0.95, 1.0), mist * up * 0.5);
		rough = lerp(rough, 0.08, up * 0.55);
		glow += float3(0.78, 0.92, 1.0) * (mist * 0.36 + ring * 0.48 + ring2 * 0.32) * up;
		glow += float3(0.92, 0.98, 1.0) * streak * mist * up * 0.28;
	} else if (theme < 10.5) {
		float2 np = xz * 0.52 + Curl2(xz * 0.28 - t * 0.05) * 0.6;
		float neb = smoothstep(0.34, 0.74, fbmSky(np + t * 0.08));
		float2 hex = abs(frac(xz * 2.0) - 0.5);
		float grid = smoothstep(0.45, 0.495, max(hex.x, hex.y));
		float pulse = 0.5 + 0.5 * sin(t * 2.2 - length(xz - 32.0) * 0.45);
		float3 nCol = lerp(float3(0.52, 0.18, 0.95), float3(0.15, 0.65, 1.0), fbmSky(np * 1.9 + 3.0));
		albedo = lerp(albedo, nCol, neb * up * 0.46);
		glow += nCol * neb * up * 0.38;
		glow += float3(0.45, 0.82, 1.0) * grid * (0.35 + pulse * 0.65) * up * 0.55;
	} else if (theme < 11.5) {
		float2 g1 = abs(frac(xz) - 0.5);
		float2 g4 = abs(frac(xz * 4.0) - 0.5);
		float seam = smoothstep(0.465, 0.495, max(g1.x, g1.y));
		float trace = smoothstep(0.45, 0.49, min(g4.x, g4.y)) * step(0.55, hash21(floor(xz * 4.0)));
		float wave = pow(0.5 + 0.5 * sin(xz.x * 0.55 + xz.y * 0.35 - t * 2.4), 6.0);
		float steam = smoothstep(0.46, 0.78, fbmSky(xz * 0.9 + float2(t * 0.35, -t * 0.18)));
		albedo = lerp(albedo, float3(0.18, 0.24, 0.3), seam * up * 0.55);
		glow += float3(0.2, 0.88, 1.0) * (trace * (0.4 + wave * 0.8) + seam * wave * 0.45) * up * 0.65;
		glow += float3(0.65, 0.8, 0.92) * steam * up * 0.2;
	} else if (theme < 12.5) {
		float2 tile = frac(xz * 0.5) - 0.5;
		float2 tid = floor(xz * 0.5);
		float r = length(tile);
		float tracery = exp(-abs(r - 0.38) * 36.0) + exp(-abs(abs(tile.x) - abs(tile.y)) * 42.0) * step(r, 0.38);
		float glass = smoothstep(0.38, 0.74, fbmSky(xz * 0.65 + float2(0.08, 0.05) * t));
		float3 gCol = lerp(float3(0.75, 0.32, 1.0), float3(1.0, 0.72, 0.28), fbmSky(xz * 0.9 + 4.2));
		albedo = lerp(albedo, gCol, glass * up * 0.36);
		glow += gCol * glass * up * 0.32;
		glow += float3(0.88, 0.68, 1.0) * saturate(tracery) * (0.55 + 0.45 * sin(t * 1.6 + hash21(tid) * 8.0)) * up * 0.52;
	} else if (theme < 13.5) {
		float2 g = xz * 1.25 + float2(sin(t * 0.25 + xz.y * 0.2), cos(t * 0.2 - xz.x * 0.2)) * 0.25;
		float2 lc = floor(g);
		float2 lf = frac(g) - 0.5 - (hash22(lc) - 0.5) * 0.35;
		float lh = hash21(lc);
		float pool = exp(-dot(lf, lf) * 14.0) * step(0.52, lh);
		float2 mistP = xz * 0.62 + Curl2(xz * 0.35 + t * 0.08) * 0.55;
		float mist = smoothstep(0.36, 0.74, fbm2(mistP - float2(t * 0.16, t * 0.08)));
		albedo = lerp(albedo, float3(1.0, 0.76, 0.36), pool * up * 0.45);
		albedo = lerp(albedo, float3(0.72, 0.78, 0.96), mist * up * 0.38);
		glow += float3(1.0, 0.74, 0.32) * pool * (0.75 + 0.25 * sin(t * 2.4 + lh * 15.0)) * up * 0.72;
		glow += float3(0.95, 0.82, 0.55) * mist * up * 0.22;
	} else if (theme < 14.5) {
		// 14: 鏡面世界 — 結晶プリズム面と虹色コースティクス、極めて低い粗さ
		float2 mv = VoronoiGap(xz * 1.65);
		float seam = 1.0 - smoothstep(0.012, 0.055, mv.y);
		float facet = hash21(floor(xz * 1.65));
		float3 prism = lerp(float3(0.68, 0.86, 1.0), float3(0.92, 0.76, 1.0), 0.5 + 0.5 * sin(facet * 12.0 + t * 0.9 + xz.x * 0.5));
		float causM = CausAt(xz * 1.2 + float2(t * 0.12, -t * 0.08), t * 0.7);
		albedo = lerp(albedo, prism, (0.28 + seam * 0.35) * up);
		rough = lerp(rough, 0.04, up * 0.82);
		nLit = normalize(nLit + float3(sin(facet * 19.0) * 0.14, 0.04, cos(facet * 23.0) * 0.14) * up);
		glow += prism * (seam * 0.55 + causM * 0.34) * up;
	} else if (theme < 15.5) {
		// 15: 天界 — 大理石の金脈・聖なる幾何模様・足元を流れる雲海ヴェール
		float2 tile = frac(xz * 0.5) - 0.5;
		float r = length(tile);
		float ring = exp(-abs(r - 0.38) * 34.0);
		float vein = 1.0 - smoothstep(0.015, 0.065, VoronoiGap(xz * 1.1 + Curl2(xz * 0.3) * 0.25).y);
		float cloudW = smoothstep(0.42, 0.78, fbmSky(xz * 0.36 - float2(t * 0.22, t * 0.08)));
		albedo = lerp(albedo, float3(1.0, 0.96, 0.84), cloudW * up * 0.36);
		albedo = lerp(albedo, float3(1.0, 0.84, 0.42), saturate(vein * 0.7 + ring * 0.5) * up * 0.52);
		rough = lerp(rough, 0.14, up * 0.55);
		glow += float3(1.0, 0.88, 0.50) * (vein * 0.42 + ring * 0.55) * (0.75 + 0.25 * sin(t * 1.6)) * up;
		glow += float3(1.0, 0.97, 0.88) * cloudW * up * 0.22;
	} else {
		// 16: メルヘン — 水彩パステル花弁と絵本タッチのきらめき
		float2 pg = xz * 2.2 + float2(sin(t * 0.35 + xz.y * 0.4), cos(t * 0.3 - xz.x * 0.4)) * 0.22;
		float2 pc = floor(pg);
		float ph = hash21(pc);
		float petal = smoothstep(0.16, 0.02, length(frac(pg) - 0.5 - (hash22(pc) - 0.5) * 0.42)) * step(0.64, ph);
		float3 pCol = lerp(float3(1.0, 0.72, 0.86), float3(1.0, 0.90, 0.56), frac(ph * 7.3));
		float brush = fbm3(xz * 1.8);
		albedo = lerp(albedo, lerp(float3(0.96, 0.82, 0.90), float3(0.84, 0.94, 0.76), brush), up * 0.28);
		albedo = lerp(albedo, pCol, petal * up * 0.65);
		glow += pCol * petal * (0.65 + 0.35 * sin(t * 2.4 + ph * 14.0)) * up * 0.58;
	}
}

// 地形と設置物だけ。画質の段は動かさない。最軽量でも一回のノイズで大きな起伏を足す。
float3 MapNudge(float3 n, float3 w)
{
	float2 p = w.xz * 1.35 + w.y * 0.45;
	float e = 0.22;
	float h0 = vnoise(p);
	float hx = vnoise(p + float2(e, 0));
	float hz = vnoise(p + float2(0, e));
	float3 tng = normalize(cross(abs(n.y) < 0.92 ? float3(0, 1, 0) : float3(1, 0, 0), n));
	float3 bn = cross(n, tng);
	return normalize(n + (tng * (h0 - hx) + bn * (h0 - hz)) * 1.15);
}

// ライティングのあと。くぼみ、谷、透過っぽい色漏れ、コート。人物には掛けない。
void MapFinish(inout float3 col, float3 albedo, float3 nGeo, float3 nLit, float3 v, float3 w, float rough, float gloss, float sh, float leaf)
{
	nGeo = normalize(nGeo);
	nLit = normalize(nLit);
	float cavity = saturate(dot(nGeo, nLit));
	float3 L = normalize(LightDir.xyz);
	float ndl = saturate(dot(nLit, L));
	float ndv = saturate(dot(nLit, v));
	if (gloss < 0.55) {
		float ao = lerp(0.62, 1.0, cavity * cavity);
		float2 crev = abs(frac(w.xz * 2.0) - 0.5);
		float seam = smoothstep(0.42, 0.5, max(crev.x, crev.y));
		ao *= lerp(1.0, 0.78, seam * saturate(nGeo.y));
		float valley = vnoise(w.xz * 0.42 + w.y * 0.15);
		ao *= lerp(0.84, 1.05, valley);
		col *= ao;
	}
	float wrap = saturate(ndl * 0.35 + 0.65);
	col += albedo * wrap * (1.0 - ndl) * (leaf > 0.5 ? 0.28 : 0.12) * sh;
	if (leaf > 0.5) col += float3(0.4, 0.72, 0.26) * wrap * (1.0 - ndl) * 0.16 * sh;
	float3 H = normalize(L + v);
	float coatP = lerp(24.0, 80.0, saturate(1.0 - rough));
	float coat = pow(saturate(dot(nLit, H)), coatP) * ndl * sh * lerp(0.45, 1.0, cavity);
	col += float3(1.0, 0.97, 0.9) * coat * (0.05 + gloss * 0.16);
	{
		float2 wind = AirMain() + AirBreeze() + float2(0.15, 0.05);
		float travel = dot(w.xz, wind);
		float up = saturate(nGeo.y);
		float sheen = pow(0.5 + 0.5 * sin(travel * 0.85 - Eye.w * (0.7 + GustAmt() * 1.2)), 4.0);
		col += albedo * sheen * up * (0.035 + GustAmt() * 0.055) * sh;
	}
	float fr = pow(1.0 - ndv, 3.0);
	col += SkyAmb.rgb * fr * (0.05 + gloss * 0.1) * (0.45 + 0.55 * sh);
	col *= lerp(0.86, 1.0, smoothstep(0.0, 0.28, ndv));
	col = ApplyFloodSubmerge(col, w, nLit, v, 0.0);
}

// 引きずり跡・焦げ・踏み荒らし・凍結を全マップ・全画質へ反映する
void ApplyGroundMarks(float2 mapxz, float3 n, inout float3 albedo, inout float3 nLit, inout float rough, inout float3 glow)
{
	[branch] if (FxNow.w < 0.5) return;
	float2 muv = saturate(mapxz * (1.0 / 64.0));
	float4 m = GroundMarks.SampleLevel(CL, muv, 0);
	float sum = m.r + m.g + m.b + m.a;
	[branch] if (sum < 0.01) return;
	float up = saturate(n.y * 1.4 - 0.2);
	bool needR = (m.r > 0.02 && up > 0.05);
	bool needG = (m.g > 0.02);
	[branch] if (needR || needG) {
		float d = 1.0 / 256.0;
		float4 mxp = GroundMarks.SampleLevel(CL, saturate(muv + float2(d, 0)), 0);
		float4 mxn = GroundMarks.SampleLevel(CL, saturate(muv - float2(d, 0)), 0);
		float4 mzp = GroundMarks.SampleLevel(CL, saturate(muv + float2(0, d)), 0);
		float4 mzn = GroundMarks.SampleLevel(CL, saturate(muv - float2(0, d)), 0);
		if (needR) {
			float gx = (mxp.r - mxn.r) * 1.85;
			float gz = (mzp.r - mzn.r) * 1.85;
			nLit = normalize(nLit + float3(gx, 0.0, gz) * up);
			albedo = lerp(albedo, albedo * float3(0.46, 0.40, 0.34), saturate(m.r * 0.85) * up);
			rough = lerp(rough, 0.28, saturate(m.r * 0.65) * up);
		}
		if (needG) {
			float gx = (mxp.g - mxn.g) * 1.6;
			float gz = (mzp.g - mzn.g) * 1.6;
			nLit = normalize(nLit + float3(-gx, 0.0, -gz) * up);
			albedo = lerp(albedo, float3(0.05, 0.04, 0.038), saturate(m.g * 0.88));
			float emb = saturate((m.g - 0.48) * 2.2) * (0.65 + 0.35 * sin(Eye.w * 4.2 + mapxz.x * 3.0));
			glow += float3(1.0, 0.36, 0.06) * emb * 0.42;
		}
	}
	if (m.b > 0.02 && up > 0.05) {
		albedo = lerp(albedo, albedo * float3(0.62, 0.66, 0.72), saturate(m.b * 0.72) * up);
		rough = lerp(rough, 0.09, saturate(m.b * 0.82) * up);
	}
	if (m.a > 0.02 && up > 0.05) {
		albedo = lerp(albedo, float3(0.76, 0.90, 1.0), saturate(m.a * 0.65) * up);
		rough = lerp(rough, 0.08, saturate(m.a * 0.8) * up);
		glow += float3(0.55, 0.85, 1.0) * saturate(m.a - 0.35) * 0.25;
	}
}

GOut GroundPS(PSIn i, float theme)
{
	float veilEdge = VeilClip(i.w);
	BeginGhost(i.pos, i.w, i.n.y);
	if (ReflectInfo.z > 0.5 && ReflectInfo.z < 1.5 && i.n.y > 0.72) discard;
	// 水底のコースティクスは氷と同じ高さでも、足元以外は水面と同様に透かす。
	if (i.c.a < 0.999) {
		float gBed = LiquidAway(i.w);
		if (gBed > sGhost) { sGhost = gBed; ClipGhost(i.pos); }
	}
	float3 n = normalize(i.n);
	float3 v = normalize(Eye.xyz - i.w);
	float cliff = n.y > 0.72 ? 0 : 1;
	float2 uv = i.w.xz * (cliff > 0.5 ? 0.26 : 0.4);
	// 水底だけ頂点αを 254 にしてある。水面と同じ波でテクスチャをずらし、底がゆれて見える。
	float bedCaus = 0;
	float2 bedDh = 0;
	if (cliff < 0.5) {
		float g = GustAmt();
		if (i.c.a < 0.999) {
			float h;
			float2 dh;
			WaterWave(i.w.xz, Eye.w, WaveAmp((float)theme), h, dh);
			float2 rdh;
			RippleH(i.w.xz, Eye.w, rdh);
			uv += (dh + rdh) * 0.16;
			bedCaus = CausAt(i.w.xz, Eye.w);
			bedDh = dh + rdh;
		}
		if (theme > 7.5 && theme < 8.5) {
			float hG;
			float2 dhG;
			WaterWave(i.w.xz - float2(0.31, -0.19) * Eye.w * (0.32 + g * 0.7), Eye.w, 0.028 + g * 0.03, hG, dhG);
			uv += dhG * (0.055 + g * 0.05);
			bedDh += dhG * (0.45 + g * 0.4);
			bedCaus = max(bedCaus, CausAt(i.w.xz - float2(0.18, -0.1) * Eye.w * 0.4, Eye.w) * (0.35 + g * 0.25));
		}
	}
	// 配列は 0..7 がアルベド、8..15 が法線。海底・滝・追加4テーマは実写を床にする。
	bool dedicated = theme > 7.5;
	float texTheme = theme;
	float tier = StageTier();
	// 氷・星空・月は、実写へ替える前の法線でハイライトを足している。他は実写が法線を捨てるので、先の DetailN は画素に出ない。
	bool ndhTheme = (theme >= 2.5 && theme < 3.5) || (theme >= 9.5 && theme < 10.5) || (theme >= 11.5 && theme < 12.5);
	bool photoNormals = false;
	if (!ndhTheme && (tier > 1.5 || dedicated)) {
		float rep0 = dedicated ? (cliff > 0.5 ? 0.36 : 0.5) : (cliff > 0.5 ? 0.22 : 0.15);
		photoNormals = Photo.SampleLevel(SL, float3(i.w.xz * rep0, theme), 0).a > 0.5;
	}
	float4 alb = dedicated ? float4(0.42, 0.42, 0.44, 1) : Ground.Sample(SL, float3(uv, texTheme));
	float3 albedo = alb.rgb * lerp(0.78, 1, alb.a) * i.c.rgb;
	if (cliff > 0.5) albedo *= 0.8;
	float3 nLit;
	[branch] if (photoNormals)
		nLit = n;
	else {
		float4 nr = dedicated ? float4(0.5, 0.5, 1, 1) : Ground.Sample(SL, float3(uv, texTheme + 8));
		nLit = DetailN(Bump(n, nr.rgb), i.w);
	}
	float rough = 0.7;
	float3 glow = 0;
	float3 f0 = float3(0.035, 0.035, 0.035);
	float burst = GustAmt();
	float3 Hsun = normalize(normalize(LightDir.xyz) + v);
	float ndhG = saturate(dot(nLit, Hsun));
	// カールを読まない地形では、法線用のノイズを回さない。
	float2 curl = float2(0, 0);
	bool useCurl = theme < 2.5 || (theme >= 3.5 && theme < 4.5) || (theme >= 5.5 && theme < 6.5) || (theme >= 7.5 && theme < 8.5) || theme >= 12.5;
	[branch] if (useCurl) curl = Curl2(i.w.xz * 0.35 + Eye.w * 0.08);
	if (theme < 0.5) {
		rough = 0.8;
		float sway = sin(i.w.x * 0.48 + i.w.z * 0.27 - Eye.w * 0.52);
		float roll = 0.5 + 0.5 * sin(i.w.x * 0.16 - Eye.w * 0.28 + i.w.z * 0.11);
		albedo *= 0.96 + sway * 0.05 * (1 - cliff);
		albedo = lerp(albedo, albedo * float3(0.9, 0.96, 0.72), roll * burst * 0.1 * (1 - cliff));
		nLit = normalize(nLit + float3(sway * 0.1 + curl.x * 0.05, 0.03, curl.y * 0.05) * (1 - cliff) * (1 + burst * 0.35));
		float pore = fbm3(i.w.xz * 4.2);
		albedo *= 0.95 + pore * 0.08;
		glow += float3(0.92, 0.88, 0.55) * Sparkle(i.w.xz, Eye.w * 0.22, 5.5, 0.992) * (1 - cliff) * 0.06;
	} else if (theme < 1.5) {
		rough = 0.58;
		if (cliff > 0.5) {
			float groove = 1 - smoothstep(0.012, 0.05, abs(frac(i.w.y * 1.15) - 0.5));
			albedo *= 1 - groove * 0.5;
			nLit = normalize(nLit + float3(0, cos(i.w.y * 7.2) * 0.4, 0));
			float strata = 0.5 + 0.5 * sin(i.w.y * 4.6);
			albedo = lerp(albedo, albedo * float3(1.15, 0.82, 0.58), strata * 0.22);
		}
		float dust = fbm2(i.w.xz * 0.12 + float2(Eye.w * 0.03, Eye.w * 0.01) + curl * 0.2);
		albedo = lerp(albedo, albedo * float3(1.22, 0.86, 0.62), dust * 0.24);
		glow += float3(0.85, 0.62, 0.32) * pow(dust, 2) * 0.1;
		glow += float3(1, 0.78, 0.42) * Sparkle(i.w.xz, Eye.w, 16.0, 0.97) * 0.18;
		nLit = normalize(nLit + float3(curl.x, 0, curl.y) * 0.08);
		float heat = pow(0.5 + 0.5 * sin(i.w.x * 1.1 + Eye.w * 1.4), 3);
		glow += float3(1, 0.55, 0.22) * heat * (1 - cliff) * 0.05;
	} else if (theme < 2.5) {
		rough = 0.38;
		f0 = float3(0.05, 0.055, 0.045);
		float dapple = pow(saturate(sin(i.w.x * 0.85 + Eye.w * 0.35) * sin(i.w.z * 0.7 - Eye.w * 0.22)), 2);
		float dapple2 = pow(saturate(sin(i.w.x * 1.55 - Eye.w * 0.18) * sin(i.w.z * 1.25 + Eye.w * 0.14)), 3);
		glow += float3(1.0, 0.92, 0.45) * dapple * 0.18;
		glow += float3(0.7, 1.0, 0.4) * dapple2 * 0.08;
		albedo *= 0.9 + dapple * 0.14;
		float moss = 1 - smoothstep(0.02, 0.08, VoronoiGap(i.w.xz * 0.7).y);
		albedo = lerp(albedo, albedo * float3(0.55, 0.78, 0.42), moss * 0.22 * (1 - cliff));
		glow += float3(1, 0.95, 0.55) * Sparkle(i.w.xz, Eye.w, 20.0, 0.97) * 0.12 * dapple;
		nLit = normalize(nLit + float3(curl.x, 0.04, curl.y) * 0.07 * (1 - cliff));
	} else if (theme < 3.5) {
		rough = 0.2;
		f0 = float3(0.065, 0.07, 0.078);
		float spark = Sparkle(i.w.xz + i.w.y, Eye.w, 14.0, 0.955) * pow(ndhG, 28);
		glow += float3(0.9, 0.96, 1) * spark * 0.42;
		float drift = pow(0.5 + 0.5 * sin(i.w.x * 0.7 + Eye.w * 0.6 + burst), 4);
		glow += float3(0.8, 0.9, 1) * drift * 0.1;
		albedo = lerp(albedo, float3(0.92, 0.95, 1), 0.1);
		float sastrugi = 0.5 + 0.5 * sin(i.w.x * 2.4 + i.w.z * 0.35);
		nLit = normalize(nLit + float3(sastrugi * 0.22, 0.05, 0.08) * (1 - cliff));
		float ice = pow(1.0 - saturate(dot(nLit, v)), 2.6);
		glow += float3(0.7, 0.88, 1) * ice * 0.12;
		float sheet = smoothstep(0.48, 0.74, fbm2(i.w.xz * 0.33 + 1.7)) * saturate(n.y);
		albedo = lerp(albedo, float3(0.66, 0.82, 0.94), sheet * 0.62);
		rough = lerp(rough, 0.04, sheet);
		float2 vgIce = VoronoiGap(i.w.xz * 0.9);
		float crack = 1.0 - smoothstep(0.008, 0.04, vgIce.y);
		albedo = lerp(albedo, albedo * float3(0.5, 0.68, 0.82), crack * sheet * 0.7);
		nLit = normalize(nLit + float3(sin(i.w.x * 6.2), 0.04, cos(i.w.z * 5.4)) * sheet * 0.16);
		albedo *= 0.94 + fbm2(i.w.xz * 6.2) * 0.1;
	} else if (theme < 4.5) {
		rough = 0.74;
		nLit = normalize(nLit + float3(cos(i.w.x * 1.7 + Eye.w * (0.6 + burst * 1.4)) * 0.18, 0.04, sin(Eye.w * 1.1 + i.w.z) * 0.12) + float3(curl.x, 0, curl.y) * 0.1);
		float sand = pow(0.5 + 0.5 * sin(i.w.x * 0.8 + i.w.z * 0.25 - Eye.w * 1.8), 3);
		float ripple = pow(0.5 + 0.5 * sin(i.w.x * 4.8 + i.w.z * 0.9), 4);
		albedo = lerp(albedo, albedo * float3(1.25, 1.05, 0.7), sand * 0.24);
		albedo = lerp(albedo, albedo * float3(1.12, 0.95, 0.62), ripple * 0.12);
		glow += float3(1, 0.82, 0.4) * sand * 0.07;
		glow += float3(1, 0.9, 0.55) * Sparkle(i.w.xz, Eye.w, 18.0, 0.96) * 0.16;
		float heat = pow(0.5 + 0.5 * sin(i.w.z * 1.6 + Eye.w * 1.8), 2);
		glow += float3(1, 0.55, 0.18) * heat * (1 - cliff) * 0.05;
	} else if (theme < 5.5) {
		rough = 0.55;
		float2 vg = VoronoiGap(i.w.xz * 0.55 + float2(Eye.w * 0.03, Eye.w * 0.012));
		float crack = 1 - smoothstep(0.02, 0.09, vg.y);
		albedo *= 1 - crack * 0.35;
		glow += float3(1.0, 0.28, 0.02) * crack * (cliff > 0.5 ? 0.32 : 0.6);
		float pulse = 0.75 + 0.25 * sin(Eye.w * 2.2 + vg.x * 6);
		glow *= pulse;
		glow += float3(1, 0.45, 0.05) * Sparkle(i.w.xz, Eye.w, 10.0, 0.94) * 0.2;
		float ash = fbm2(i.w.xz * 0.28 + Eye.w * 0.04);
		albedo = lerp(albedo, albedo * float3(0.55, 0.48, 0.42), ash * 0.18);
		nLit = normalize(nLit + float3(0, crack * 0.25, 0));
	} else if (theme < 6.5) {
		rough = 0.26;
		f0 = float3(0.05, 0.06, 0.04);
		float caus = CausAt(i.w.xz * 0.55, Eye.w);
		glow += float3(0.35, 1.0, 0.45) * caus * 0.24;
		albedo = lerp(albedo, albedo * float3(0.7, 0.85, 0.55), 0.12);
		float film = pow(0.5 + 0.5 * sin(i.w.x * 3.2 + i.w.z * 2.1 + Eye.w * 0.5), 3);
		albedo = lerp(albedo, albedo * float3(0.45, 0.7, 0.38), film * 0.2 * (1 - cliff));
		glow += float3(0.55, 1, 0.4) * Sparkle(i.w.xz, Eye.w, 9.0, 0.93) * 0.14;
		nLit = normalize(nLit + float3(curl.x, 0.06, curl.y) * 0.09);
	} else if (theme < 7.5) {
		rough = 0.46;
		f0 = float3(0.05, 0.05, 0.055);
		float2 vg = VoronoiGap(i.w.xz * 0.42);
		float moss = 1 - smoothstep(0.015, 0.07, vg.y);
		albedo = lerp(albedo, albedo * float3(0.45, 0.72, 0.4), moss * 0.34);
		float rune = pow(0.5 + 0.5 * sin(i.w.x * 1.3 + Eye.w * 0.7), 8) * pow(0.5 + 0.5 * sin(i.w.z * 1.1 - Eye.w * 0.4), 8);
		glow += float3(0.45, 0.7, 1) * rune * (1 - cliff) * 0.42;
		glow += float3(0.7, 0.85, 1) * step(0.97, hash21(floor(i.w.xz * 3))) * (0.4 + 0.3 * sin(Eye.w * 2));
		float dust = fbm3(i.w.xz * 0.22 + Eye.w * 0.02);
		albedo = lerp(albedo, albedo * float3(0.78, 0.76, 0.7), dust * 0.14);
		glow += float3(0.85, 0.8, 0.7) * Sparkle(i.w.xz, Eye.w, 14.0, 0.97) * 0.1;
	} else if (theme < 8.5) {
		rough = 0.28;
		f0 = float3(0.05, 0.075, 0.1);
		albedo *= lerp(float3(0.62, 0.82, 0.74), float3(0.45, 0.7, 0.88), 0.4);
		float rip = 0.5 + 0.5 * sin(i.w.x * 2.6 + i.w.z * 0.5 + Eye.w * 0.4);
		albedo *= 0.8 + rip * 0.22;
		float caus = CausAt(i.w.xz, Eye.w);
		glow += float3(0.35, 0.85, 1) * caus * 0.18 * saturate(n.y);
		float ray = pow(saturate(0.5 + 0.5 * sin(i.w.x * 0.35 + i.w.z * 0.12 + Eye.w * 0.35)), 5);
		ray *= pow(saturate(0.5 + 0.5 * sin(i.w.z * 0.22 - Eye.w * 0.18)), 3);
		glow += float3(0.45, 0.85, 1) * ray * saturate(n.y) * 0.1;
		float bio = Sparkle(i.w.xz, Eye.w, 7.0, 0.9);
		glow += float3(0.15, 0.95, 0.7) * bio * 0.16 * saturate(n.y);
		nLit = normalize(nLit + float3(curl.x - bedDh.x, 0.04, curl.y - bedDh.y) * 0.14);
		float sand = fbm2(i.w.xz * 1.8);
		albedo = lerp(albedo, albedo * float3(0.7, 0.62, 0.4), sand * 0.12);
		albedo *= 0.97 + saturate(dot(bedDh, bedDh) * 8.0) * 0.06;
	} else if (theme < 9.5) {
		rough = 0.38;
		f0 = float3(0.07, 0.075, 0.08);
		albedo *= float3(0.78, 0.86, 0.9);
		float spray = pow(saturate(sin(i.w.x * 1.4 + Eye.w * 2.2) * sin(i.w.z * 0.9 - Eye.w * 1.4)), 2);
		glow += float3(0.85, 0.95, 1) * spray * 0.3;
		float sheet = pow(0.5 + 0.5 * sin(i.w.z * 0.8 - Eye.w * 2.6), 3);
		glow += float3(0.7, 0.88, 1) * sheet * 0.14;
		albedo = lerp(albedo, float3(0.75, 0.86, 0.92), spray * 0.18);
		glow += float3(1, 1, 1) * Sparkle(i.w.xz, Eye.w, 24.0, 0.95) * 0.22;
		float wetR = 0.5 + 0.5 * sin(i.w.x * 5.0 + Eye.w * 1.1);
		nLit = normalize(nLit + float3(wetR * 0.12, 0.06, spray * 0.1));
		albedo *= 0.9 + fbm2(i.w.xz * 5.5) * 0.14;
	} else if (theme < 10.5) {
		rough = 0.28;
		f0 = float3(0.12, 0.13, 0.18);
		albedo *= float3(0.78, 0.84, 1.05);
		float panel = step(0.88, frac(sin(floor(i.w.x * 2.0) * 12.3 + floor(i.w.z * 2.0) * 7.1)));
		glow += float3(0.55, 0.78, 1) * panel * 0.22;
		glow += float3(0.82, 0.92, 1) * pow(ndhG, 22) * 0.16;
		float score = 1 - smoothstep(0.01, 0.05, abs(frac(i.w.x * 3.4 + i.w.z * 0.2) - 0.5));
		albedo *= 1 - score * 0.14;
		float star = Sparkle(i.w.xz, Eye.w, 5.0, 0.9);
		glow += float3(0.85, 0.92, 1) * star * 0.28;
		float frost = fbmSky(i.w.xz * 4.2);
		albedo = lerp(albedo, albedo * float3(0.9, 0.94, 1.08), frost * 0.16);
		float neb = 0.5 + 0.5 * sin(i.w.x * 0.35 + Eye.w * 0.12) * sin(i.w.z * 0.28);
		glow += lerp(float3(0.45, 0.22, 0.85), float3(0.22, 0.55, 1), neb) * neb * (1 - cliff) * 0.12;
	} else if (theme < 11.5) {
		rough = 0.24;
		f0 = float3(0.13, 0.14, 0.15);
		albedo *= float3(0.72, 0.78, 0.84);
		float seam = pow(0.5 + 0.5 * sin(i.w.x * 8.0), 16) + pow(0.5 + 0.5 * sin(i.w.z * 8.0), 16);
		albedo *= 1 - seam * 0.28;
		float lamp = step(0.96, hash21(floor(i.w.xz * 1.5)));
		glow += float3(1, 0.45, 0.15) * lamp * 0.5 + float3(0.2, 0.7, 1) * lamp * 0.24;
		float scan = 0.5 + 0.5 * sin(i.w.z * 22.0 + Eye.w * 4.0);
		glow += float3(0.25, 0.85, 1) * scan * 0.05 * (1 - cliff);
		float frost = pow(0.5 + 0.5 * sin(i.w.x * 12.0), 10);
		albedo = lerp(albedo, float3(0.85, 0.9, 0.95), frost * 0.12);
		nLit = normalize(nLit + float3(seam * 0.15, 0, 0));
	} else if (theme < 12.5) {
		rough = 0.18;
		f0 = float3(0.11, 0.1, 0.13);
		albedo = lerp(albedo, albedo * float3(0.95, 0.9, 1.05), 0.42);
		float vein = pow(0.5 + 0.5 * sin(i.w.x * 1.7 + i.w.z * 0.6), 6);
		albedo = lerp(albedo, float3(0.82, 0.74, 0.92), vein * 0.22);
		glow += float3(0.62, 0.38, 0.92) * (1 - cliff) * 0.18;
		float moon = pow(ndhG, 28);
		glow += float3(0.88, 0.8, 1) * moon * 0.18;
		float polish = fbmSky(i.w.xz * 8.0);
		albedo *= 0.96 + polish * 0.1;
		glow += float3(1, 0.86, 0.52) * Sparkle(i.w.xz, Eye.w, 9.0, 0.96) * 0.2;
		float win = step(0.975, hash21(floor(i.w.xz * 1.8))) * saturate(n.y);
		glow += float3(1, 0.78, 0.38) * win * 0.55;
		float rune = pow(0.5 + 0.5 * sin(i.w.x * 2.4 + Eye.w * 0.55), 10) * pow(0.5 + 0.5 * sin(i.w.z * 1.8 - Eye.w * 0.4), 10);
		glow += float3(0.7, 0.45, 1) * rune * (1 - cliff) * 0.28;
		float torch = exp(-length(frac(i.w.xz * 0.42) - 0.5) * 10.0);
		glow += float3(1, 0.55, 0.18) * torch * 0.16 * saturate(n.y);
	} else if (theme < 13.5) {
		rough = 0.36;
		f0 = float3(0.07, 0.08, 0.1);
		albedo = lerp(albedo, float3(0.82, 0.86, 0.95), 0.35);
		float mist = 0.5 + 0.5 * sin(i.w.x * 0.4 + Eye.w * 0.3);
		glow += float3(1, 0.9, 0.7) * mist * saturate(n.y) * 0.14;
		float lantern = step(0.97, hash21(floor(i.w.xz * 2.0)));
		glow += float3(1, 0.78, 0.4) * lantern * 0.62;
		float pool = exp(-length(frac(i.w.xz * 0.55) - 0.5) * 8.0);
		glow += float3(1, 0.72, 0.35) * pool * 0.12 * saturate(n.y);
		glow += float3(1, 0.9, 0.55) * Sparkle(i.w.xz, Eye.w, 13.0, 0.96) * 0.16;
		nLit = normalize(nLit + float3(curl.x, 0.03, curl.y) * 0.06);
	} else if (theme < 14.5) {
		rough = 0.06;
		f0 = float3(0.14, 0.16, 0.20);
		float frM = pow(1.0 - saturate(dot(nLit, v)), 2.4);
		albedo = lerp(albedo * float3(0.74, 0.86, 0.98), float3(0.84, 0.92, 1.0), frM * 0.55);
		float gridM = smoothstep(0.46, 0.495, max(abs(frac(i.w.x) - 0.5), abs(frac(i.w.z) - 0.5)));
		glow += float3(0.68, 0.88, 1.0) * (gridM * 0.22 + pow(ndhG, 36.0) * 0.28);
		glow += float3(0.86, 0.94, 1.0) * Sparkle(i.w.xz, Eye.w, 18.0, 0.955) * 0.24;
	} else if (theme < 15.5) {
		rough = 0.18;
		f0 = float3(0.12, 0.10, 0.06);
		albedo = lerp(albedo, float3(0.96, 0.92, 0.80), 0.38);
		float marble = 0.5 + 0.5 * sin(i.w.x * 1.4 + fbm2(i.w.xz * 0.8) * 4.2);
		albedo = lerp(albedo, float3(1.0, 0.88, 0.56), pow(marble, 5.0) * 0.26);
		glow += float3(1.0, 0.92, 0.62) * (pow(ndhG, 26.0) * 0.22 + Sparkle(i.w.xz, Eye.w, 14.0, 0.96) * 0.22);
		nLit = normalize(nLit + float3(curl.x, 0.03, curl.y) * 0.04);
	} else {
		rough = 0.42;
		f0 = float3(0.05, 0.05, 0.06);
		albedo = lerp(albedo, float3(0.94, 0.82, 0.88), 0.26);
		float dappleM = pow(saturate(sin(i.w.x * 0.75 + Eye.w * 0.28) * sin(i.w.z * 0.65 - Eye.w * 0.22)), 2.0);
		glow += float3(1.0, 0.82, 0.90) * dappleM * 0.18 * saturate(n.y);
		glow += float3(1.0, 0.92, 0.62) * Sparkle(i.w.xz, Eye.w, 15.0, 0.955) * 0.22;
		nLit = normalize(nLit + float3(curl.x, 0.03, curl.y) * 0.05);
	}
	GroundSurfaceLayer(theme, i.w, n, cliff, Eye.w, burst, albedo, nLit, rough, glow);
	{
		float rep = dedicated ? (cliff > 0.5 ? 0.36 : 0.5) : (cliff > 0.5 ? 0.22 : 0.15);
		float2 puv = i.w.xz * rep;
		bool enterPom = !dedicated && cliff < 0.5 && tier > 3.5;
		if (enterPom && !photoNormals && ndhTheme)
			enterPom = Photo.SampleLevel(SL, float3(puv, theme), 0).a > 0.5;
		else if (enterPom && !photoNormals)
			enterPom = false;
		[branch] if (enterPom) {
			int steps = (ReflectInfo.z > 0.5) ? 4 : ((tier > 5.5) ? 14 : ((tier > 4.5) ? 8 : 4));
			if (ReflectInfo.z < 0.5 && (theme < 0.5 || (theme > 1.5 && theme < 2.5) || (theme > 6.5 && theme < 7.5)))
				steps = (tier > 5.5) ? 8 : 4;
			float scale = (tier > 5.5) ? 0.05 : ((tier > 4.5) ? 0.036 : 0.022);
			float3 viewTo = normalize(i.w - Eye.xyz);
			float2 dir = viewTo.xz / max(abs(viewTo.y), 0.45) * scale;
			float2 st = dir / steps;
			float h = 1;
			[loop] for (int s = 0; s < steps; s++) {
				float lum = dot(Photo.SampleLevel(SL, float3(puv, theme + 17), 0).rgb, float3(0.30, 0.59, 0.11));
				if (lum >= h) break;
				h -= 1.0 / steps;
				puv -= st;
			}
		}
		float4 ph = Photo.Sample(SL, float3(puv, theme));
		if (ph.a > 0.5) {
			float3 alb = ph.rgb;
			bool tri = dedicated || (tier > 1.5 && cliff > 0.5);
			if (tri && cliff > 0.5) {
				float3 w = abs(n);
				w /= max(w.x + w.y + w.z, 1e-3);
				float3 sx = Photo.Sample(SL, float3(i.w.zy * rep, theme)).rgb;
				float3 sz = Photo.Sample(SL, float3(i.w.xy * rep, theme)).rgb;
				alb = sx * w.x + alb * w.y + sz * w.z;
			}
			if (dedicated) {
				albedo = alb;
				if (theme < 8.5) albedo = lerp(albedo, albedo * float3(0.45, 0.78, 0.95), 0.5);
				else if (theme < 9.5) albedo *= float3(0.9, 0.96, 0.92);
				else if (theme < 10.5) albedo = saturate(pow(max(albedo, 0.001), 0.55) * 1.32);
				else if (theme < 11.5) albedo = saturate(albedo * 1.75 + 0.07);
				else if (theme < 12.5) albedo = saturate(albedo * 1.38 + 0.07);
				else if (theme < 13.5) albedo = lerp(albedo, albedo * float3(0.88, 0.90, 1.06), 0.35);
				else if (theme < 14.5) albedo = lerp(albedo * float3(0.76, 0.88, 1.02), float3(0.84, 0.92, 1.0), 0.24);
				else if (theme < 15.5) albedo = saturate(albedo * float3(1.12, 1.05, 0.88) + 0.04);
				else albedo = saturate(albedo * float3(1.06, 0.94, 1.02) + 0.03);
			} else {
				if (tier > 3.5) {
					float3 far = Photo.Sample(SL, float3(puv * 0.23, theme)).rgb;
					alb = lerp(alb, far, 0.26);
				}
				if (tier > 4.5) {
					float3 grit = Photo.Sample(SL, float3(i.w.xz * 0.46, theme)).rgb;
					alb = lerp(alb, grit, 0.2);
				}
				float photoMix = tier < 0.5 ? 0.48 : (tier < 1.5 ? 0.62 : (tier < 2.5 ? 0.76 : (tier < 3.5 ? 0.86 : 0.93)));
				albedo = lerp(albedo, alb, photoMix);
				if (theme > 5.5 && theme < 6.5) albedo *= lerp(float3(1, 1, 1), float3(0.7, 0.88, 0.62), 0.24);
				else if (theme > 4.5 && theme < 5.5) albedo *= lerp(float3(1, 1, 1), float3(0.9, 0.62, 0.5), 0.34);
			}
			if (tier > 1.5 || dedicated) {
				float3 pn = Photo.Sample(SL, float3(puv, theme + 17)).rgb;
			if (tier > 4.5 && !(theme > 9.5 && theme < 12.5)) {
				float3 pn2 = Photo.Sample(SL, float3(i.w.xz * 0.46, theme + 17)).rgb;
				pn = lerp(pn, pn2, 0.35);
			}
				nLit = DetailN(Bump(n, pn), i.w);
			}
		}
	}
	{
		float4 gx = GroundX.Sample(SL, float3(i.w.xz * (cliff > 0.5 ? 0.17 : 0.29), theme));
		if (gx.a > 0.45) {
			float mixX = dedicated ? 0.22 : 0.36;
			albedo = lerp(albedo, gx.rgb * i.c.rgb, mixX);
			float3 gx2 = GroundX.Sample(SL, float3(i.w.xz * 0.51, theme)).rgb;
			albedo = lerp(albedo, gx2 * i.c.rgb, mixX * 0.35);
		}
	}
	{
		float skin = DewAmt();
		float wet = ThemeWet(theme);
		if (skin > 0.001 && !(theme > 9.5 && theme < 12.5)) {
			float pore = (ReflectInfo.z > 0.5) ? 0.5 : fbm2(i.w.xz * 11.0 + i.w.y * 3.0);
			albedo *= lerp(1.0, 0.9 + pore * 0.16, skin * 0.55);
		}
		float ndvS = saturate(dot(nLit, v));
		glow += SkyAmb.rgb * pow(1.0 - ndvS, 3.2) * wet * (0.08 + skin * 0.12) * (1.0 - cliff * 0.4);
		rough = saturate(rough - wet * 0.16 * skin);
		f0 = lerp(f0, f0 + 0.028, wet * skin);
		if (skin > 0.4) {
			float wrap = saturate(dot(nLit, normalize(LightDir.xyz)) * 0.45 + 0.55);
			glow += albedo * wrap * skin * 0.045;
		}
	}
	{
		float face = saturate(n.y);
		float rain = max(RainFilm(), max(FxMore.x * 0.65, FloodCover(i.w.y)));
		if (rain > 0.01 && !(theme > 4.5 && theme < 5.5)) {
			float pud = smoothstep(0.34, 0.7, fbm2(i.w.xz * 0.62 + 2.4));
			float wet = face * lerp(0.55, 1.0, pud) * saturate(rain);
			albedo *= lerp(1.0, 0.68, wet * 0.72);
			rough = lerp(rough, 0.07, wet * 0.9);
			f0 = lerp(f0, float3(0.045, 0.05, 0.055), wet);
			if (tier > 1.5) {
				float h;
				float2 dh;
				WaterWave(i.w.xz, Eye.w, 0.04, h, dh);
				nLit = normalize(nLit + float3(-dh.x, 0.0, -dh.y) * wet * 2.0);
			}
			if (RainFilm() > 0.5 && face > 0.45) {
				float2 wdr = (AirMain() + AirBreeze()) * 0.22;
				float2 rg = i.w.xz * 2.6 - wdr * Eye.w;
				float2 rc = floor(rg);
				float ph = frac(Eye.w * 1.32 + hash21(rc));
				float ring = exp(-abs(length(frac(rg) - 0.5) - ph * 0.44) * 32.0) * (1.0 - ph) * step(0.42, hash21(rc + 3.7));
				glow += float3(0.76, 0.90, 1.0) * ring * wet * 0.40;
				nLit = normalize(nLit + float3((frac(rg.x) - 0.5), 0.0, (frac(rg.y) - 0.5)) * ring * wet * 0.55);
			}
		}
		float frost = FrostFilm();
		if (frost > 0.0 && !(theme > 4.5 && theme < 5.5)) {
			float sheetW = smoothstep(0.34, 0.68, fbm2(i.w.xz * 0.48 + 4.0));
			float iceW = face * sheetW * frost;
			albedo = lerp(albedo, float3(0.84, 0.92, 1.0), iceW * 0.46);
			rough = lerp(rough, 0.05, iceW);
			nLit = normalize(nLit + float3(sin(i.w.x * 7.0), 0.03, cos(i.w.z * 6.2)) * iceW * 0.12);
			glow += float3(0.88, 0.96, 1.0) * Sparkle(i.w.xz, Eye.w, 16.0, 0.96) * iceW * 0.22;
		}
	}
	nLit = MapNudge(nLit, i.w);
	ApplyGroundMarks(i.mapxz.xy, n, albedo, nLit, rough, glow);
	float sh = ShadowAt(i.w, n);
	float3 col = Lit(albedo, nLit, v, rough, f0, sh, 0);
	col += glow * (0.7 + tier * 0.22);
	if (bedCaus > 0) {
		float3 causCol = float3(0.65, 0.85, 1);
		if (theme > 4.5 && theme < 5.5) causCol = float3(1, 0.55, 0.25);
		else if (theme > 5.5 && theme < 6.5) causCol = float3(0.45, 0.85, 0.4);
		else if (theme > 2.5 && theme < 3.5) causCol = float3(0.85, 0.93, 1);
		else if (theme > 0.5 && theme < 1.5) causCol = float3(0.9, 0.7, 0.4);
		else if (theme > 7.5 && theme < 8.5) causCol = float3(0.35, 0.75, 1);
		else if (theme > 8.5 && theme < 9.5) causCol = float3(0.85, 0.95, 1);
		else if (theme > 12.5) causCol = float3(1, 0.82, 0.45);
		col += causCol * bedCaus * 0.62;
	}
	if (cliff < 0.5) {
		float2 g = abs(frac(i.w.xz) - 0.5);
		float edge = smoothstep(0.475, 0.5, max(g.x, g.y));
		col *= 1. - edge * (theme > 2.5 && theme < 4.5 ? 0.08 : 0.16);
	}
	if (Q.x > 4.5) {
		float3 L = normalize(LightDir.xyz);
		float3 H = normalize(L + v);
		float sp = pow(saturate(dot(nLit, H)), Q.x > 5.5 ? 52. : 30.);
		col += float3(1, 0.98, 0.92) * sp * saturate(dot(nLit, L)) * (Q.x > 5.5 ? 0.09 : 0.045);
	}
	if (!(theme > 9.5 && theme < 12.5)) {
		float microF = (Q.x > 2.5) ? 18.0 : 11.0;
		float micro = fbmSky(i.w.xz * microF + i.w.y * 2.0);
		col *= 0.95 + micro * ((Q.x > 4.5) ? 0.09 : 0.05);
	}
	float glossF = FloorGloss(theme, nLit.y, i.w.xz);
	if (tier > 1.5) {
		float gloss = glossF * lerp(1.0, 0.10, saturate(sGhost));
		ApplyReflect(col, nLit, v, i.w, rough, gloss);
		if (cliff < 0.5 && gloss > 0.18) {
			float2 ge = abs(frac(i.w.xz) - 0.5);
			float edge2 = smoothstep(0.468, 0.5, max(ge.x, ge.y));
			col *= 1.0 - edge2 * 0.3;
		}
	}
	MapFinish(col, albedo, n, nLit, v, i.w, rough, glossF, sh, 0);
	col = lerp(col, float3(1.0, 0.85, 0.46), veilEdge * 0.85);
	col += float3(1.0, 0.78, 0.34) * veilEdge * 0.45;
	return Emit(float4(GhostCol(FogAt(col, i.w)), GhostA(1)), i.w);
}

GOut ExtraGround(PSIn i, float kind)
{
	float veilEdge = VeilClip(i.w);
	BeginGhost(i.pos, i.w, i.n.y);
	if (ReflectInfo.z > 0.5 && ReflectInfo.z < 1.5 && i.n.y > 0.72) discard;
	if (i.c.a < 0.999) {
		float gBed = LiquidAway(i.w);
		if (gBed > sGhost) { sGhost = gBed; ClipGhost(i.pos); }
	}
	float3 n = normalize(i.n);
	float3 v = normalize(Eye.xyz - i.w);
	float cliff = n.y > 0.72 ? 0 : 1;
	float3 albedo = float3(0.7, 0.7, 0.7);
	float3 nLit = n;
	float rough = 0.4;
	float3 glow = 0;
	float3 f0 = float3(0.04, 0.04, 0.04);
	float gloss = 0.2;
	float t = Eye.w;
	float2 xz = i.w.xz;
	[branch] if (kind < 0.5) {
		float ndv = saturate(dot(n, v));
		float fres = pow(1.0 - ndv, 2.2);
		float2 cell = floor(xz * 1.6);
		float facet = hash21(cell);
		float3 axis = normalize(float3(sin(facet * 6.28318), 0.62, cos(facet * 5.1)));
		float3 prism = 0.5 + 0.5 * cos(float3(0.0, 2.094, 4.188) + facet * 6.283 + (1.0 - ndv) * 4.5 + t * 0.45);
		albedo = lerp(float3(0.03, 0.045, 0.068), lerp(float3(0.66, 0.84, 0.98), prism, 0.24), fres);
		float cau = pow(saturate(sin(xz.x * 5.2 + t * 0.65) * sin(xz.y * 4.1 - t * 0.48)), 6.0);
		float barrier = exp(-abs(frac(i.w.y * 0.42 + t * 0.02) - 0.5) * 22.0);
		float2 hf = abs(frac(xz * 0.85) - 0.5);
		float hex = smoothstep(0.46, 0.5, max(hf.x, hf.y * 0.86));
		glow += lerp(float3(0.62, 0.84, 1.0), prism, 0.32) * (fres * 0.88 + barrier * 0.7 + hex * fres * 0.48 + cau * 0.45);
		nLit = normalize(n + axis * 0.26 * (1.0 - fres));
		rough = lerp(0.012, 0.065, 1.0 - fres);
		f0 = lerp(float3(0.05, 0.055, 0.068), float3(0.18, 0.22, 0.28), fres);
		gloss = lerp(0.96, 1.0, fres);
	} else if (kind < 1.5) {
		float ndv = saturate(dot(n, v));
		float fres = pow(1.0 - ndv, 2.1);
		float2 cu = xz * 0.08;
		float cloud = smoothstep(0.32, 0.7, fbmSky(cu + float2(t * 0.02, t * 0.01)));
		float vein = pow(saturate(1.0 - abs(sin(xz.x * 0.85 + fbmSky(xz * 0.45) * 3.6))), 6.0);
		albedo = lerp(float3(1.0, 0.80, 0.50), float3(1.0, 0.97, 0.88), cloud);
		albedo = lerp(albedo, float3(0.98, 0.84, 0.46), vein * 0.42);
		albedo = lerp(albedo * 0.68, float3(1.0, 0.95, 0.76), fres);
		float2 cell = floor(xz * 0.7);
		float facet = hash21(cell);
		float3 axis = normalize(float3(sin(facet * 6.2) * 0.40, 1.0, cos(facet * 4.4) * 0.40));
		float shell = exp(-abs(length(frac(xz * 0.07) - 0.5) - 0.3) * 16.0);
		float barrier = exp(-abs(frac(i.w.y * 0.28 + 0.15) - 0.5) * 20.0);
		glow += float3(1.0, 0.87, 0.50) * (fres * 0.78 + shell * 0.65 + barrier * 0.4 + vein * 0.26);
		float shaft = pow(saturate(0.5 + 0.5 * sin(xz.x * 0.18 + t * 0.04)), 10.0);
		glow += float3(1.0, 0.93, 0.66) * shaft * 0.26;
		nLit = normalize(n * 0.65 + axis * 0.35);
		rough = lerp(0.05, 0.20, 1.0 - fres);
		f0 = lerp(float3(0.09, 0.075, 0.045), float3(0.88, 0.72, 0.32), vein * 0.45);
		gloss = lerp(0.84, 0.98, fres);
	} else {
		float wash = fbmSky(xz * 0.06);
		float wash2 = fbmSky(xz * 0.15 + 3.2);
		float paper = (hash21(floor(xz * 42.0)) - 0.5) * 0.05;
		albedo = lerp(float3(0.98, 0.91, 0.72), float3(0.54, 0.79, 0.48), wash);
		albedo = lerp(albedo, float3(0.96, 0.62, 0.58), smoothstep(0.58, 0.86, wash2) * 0.5);
		albedo += paper;
		float2 sw = float2(xz.x + sin(xz.y * 0.65) * 0.9, xz.y + cos(xz.x * 0.4) * 0.4);
		float ink = exp(-abs(sin(sw.x * 0.85 + sw.y * 0.22)) * 16.0);
		glow += float3(1.0, 0.80, 0.36) * ink * 0.44;
		float2 hc = floor(xz * 0.18);
		float2 hf = frac(xz * 0.18) - 0.5;
		float win = exp(-dot(hf, hf) * 30.0) * step(0.8, hash21(hc));
		albedo = lerp(albedo, float3(1.0, 0.76, 0.40), win);
		glow += float3(1.0, 0.68, 0.26) * win * 0.92;
		float2 bc = floor(xz * 0.48);
		float2 bf = frac(xz * 0.48) - 0.5;
		float bloom = smoothstep(0.4, 0.02, length(bf)) * step(0.58, hash21(bc));
		float3 petal = lerp(float3(0.98, 0.72, 0.64), float3(0.72, 0.58, 0.94), hash21(bc + 2.0));
		albedo = lerp(albedo, petal, bloom * 0.72);
		glow += petal * bloom * 0.16;
		rough = saturate(0.48 + paper * 1.4);
		f0 = float3(0.055, 0.05, 0.045);
		gloss = 0.48;
		nLit = normalize(n + float3(paper * 1.8, 0.12, -paper * 1.6));
	}
	albedo *= lerp(float3(1, 1, 1), i.c.rgb, kind < 0.5 ? 0.08 : 0.18);
	albedo *= lerp(1.0, 0.72, cliff);
	if (kind > 1.5) gloss *= saturate(n.y * 1.15);
	ApplyGroundMarks(i.mapxz.xy, n, albedo, nLit, rough, glow);
	float sh = ShadowAt(i.w, n);
	float3 col = Lit(albedo, nLit, v, rough, f0, sh, 0);
	col += glow;
	ApplyReflect(col, nLit, v, i.w, rough, gloss * lerp(1.0, 0.08, saturate(sGhost)));
	MapFinish(col, albedo, n, nLit, v, i.w, rough, gloss, sh, 0);
	col = lerp(col, float3(1.0, 0.85, 0.46), veilEdge * 0.85);
	col += float3(1.0, 0.78, 0.34) * veilEdge * 0.45;
	return Emit(float4(GhostCol(FogAt(col, i.w)), GhostA(1)), i.w);
}
GOut PSGM(PSIn i) { return ExtraGround(i, 0); }
GOut PSGH(PSIn i) { return ExtraGround(i, 1); }
GOut PSGK(PSIn i) { return ExtraGround(i, 2); }

GOut PSG0(PSIn i) { return GroundPS(i, 0); }
GOut PSG1(PSIn i) { return GroundPS(i, 1); }
GOut PSG2(PSIn i) { return GroundPS(i, 2); }
GOut PSG3(PSIn i) { return GroundPS(i, 3); }
GOut PSG4(PSIn i) { return GroundPS(i, 4); }
GOut PSG5(PSIn i) { return GroundPS(i, 5); }
GOut PSG6(PSIn i) { return GroundPS(i, 6); }
GOut PSG7(PSIn i) { return GroundPS(i, 7); }
GOut PSG8(PSIn i) { return GroundPS(i, 8); }
GOut PSG9(PSIn i) { return GroundPS(i, 9); }
GOut PSG10(PSIn i) { return GroundPS(i, 10); }
GOut PSG11(PSIn i) { return GroundPS(i, 11); }
GOut PSG12(PSIn i) { return GroundPS(i, 12); }
GOut PSG13(PSIn i) { return GroundPS(i, 13); }
GOut PSGX(PSIn i) { return GroundPS(i, FogColor.a); }

GOut PSProp(PSIn i)
{
	float veilEdge = VeilClip(i.w);
	// mode 9 は足元の輪。別階でも捨てず、視界の外でも色を残す。
	if (!(Params.y > 8.5 && Params.y < 9.5)) {
		if (GustGone(i.w) > 0.5) clip(-1);
		BeginGhost(i.pos, i.w, i.n.y);
	}
	float3 n = normalize(i.n);
	float3 v = normalize(Eye.xyz - i.w);
	float chipEdge = 0.0;
	if (Extra.x > 0.01 && !(Params.y > 8.5 && Params.y < 9.5)) {
		float nz = fbm2(i.w.xz * 4.2 + i.w.y * 3.1) * 0.65 + vnoise(i.w.xy * 7.5 + i.w.z * 5.2) * 0.35;
		float cut = Extra.x * 0.62;
		clip(nz - cut);
		chipEdge = 1.0 - smoothstep(0.0, 0.10, nz - cut);
	}
	float mat = Params.z;
	float leaf = saturate((1 - i.c.a) * 4);
	float3 albedo;
	float3 nLit = n;
	float rough = 0.55;
	float3 f0 = float3(0.04, 0.04, 0.04);
	if (mat < 0.5) {
		float bAlb = 0, bNrm = 1;
		if ((FogColor.a > 2.5 && FogColor.a < 3.5) || (FogColor.a > 4.5 && FogColor.a < 5.5)) { bAlb = 8; bNrm = 9; }
		albedo = lerp(Tri(Mat, bAlb, i.w, n, 0.85), Tri(Mat, 2, i.w, n, 0.7), leaf);
		nLit = Bump(n, Mat.Sample(SL, float3(i.w.xz * 0.8, leaf > 0.5 ? 3 : bNrm)).rgb);
		rough = lerp(0.72, 0.5, leaf);
	} else if (mat < 1.5) {
		float rAlb = 4, rNrm = 5;
		if ((FogColor.a > 3.5 && FogColor.a < 5.5) || (FogColor.a > 0.5 && FogColor.a < 1.5)) { rAlb = 10; rNrm = 11; }
		albedo = Tri(Mat, rAlb, i.w, n, 0.32);
		nLit = Bump(n, Mat.Sample(SL, float3(i.w.xz * 0.32, rNrm)).rgb);
		rough = 0.66;
		if (FogColor.a > 2.5 && FogColor.a < 3.5)
			albedo = lerp(albedo, float3(0.86, 0.9, 0.95), saturate(n.y) * 0.6);
		else if (FogColor.a > 4.5 && FogColor.a < 5.5)
			albedo *= float3(0.72, 0.62, 0.58);
	} else if (mat < 2.5) {
		albedo = Tri(Mat, 6, i.w, n, 0.65);
		nLit = Bump(n, Mat.Sample(SL, float3(i.w.xz * 0.65, 7)).rgb);
		rough = 0.42;
		f0 = float3(0.05, 0.045, 0.03);
	} else if (mat < 3.5) {
		albedo = Tex.Sample(SL, i.uv).rgb * i.c.rgb;
		rough = 0.5;
	} else if (mat < 4.5) {
		albedo = Tri(Ground, 7, i.w, n, 0.45);
		nLit = Bump(n, Ground.Sample(SL, float3(i.w.xz * 0.45, 15)).rgb);
		rough = 0.46;
		f0 = float3(0.05, 0.05, 0.055);
	} else if (mat < 5.5) {
		albedo = Tri(Mat, 12, i.w, n, 0.9);
		nLit = Bump(n, Mat.Sample(SL, float3(i.w.xz * 0.9, 13)).rgb);
		rough = 0.62;
	} else if (mat < 6.5) {
		albedo = Tri(Mat, 14, i.w, n, 1.1);
		nLit = Bump(n, Mat.Sample(SL, float3(i.w.xz * 1.1, 15)).rgb);
		rough = 0.28;
		f0 = float3(0.08, 0.08, 0.09);
	} else if (mat < 7.5) {
		albedo = Tri(Mat, 12, i.w, n, 0.7) * float3(1.15, 0.72, 0.28);
		nLit = Bump(n, Mat.Sample(SL, float3(i.w.xz * 0.7, 13)).rgb);
		rough = 0.48;
	} else {
		albedo = Tri(Mat, 2, i.w, n, 0.55) * float3(0.65, 0.9, 0.7);
		nLit = Bump(n, Mat.Sample(SL, float3(i.w.xz * 0.55, 3)).rgb);
		rough = 0.38;
		f0 = float3(0.05, 0.06, 0.05);
	}
	albedo *= Tint.rgb;
	nLit = DetailN(nLit, i.w);
	nLit = MapNudge(nLit, i.w);
	{
		float thP = FogColor.a;
		float fresP = pow(1.0 - saturate(dot(nLit, v)), 2.2);
		if (thP > 0.5 && thP < 1.5) {
			float dustP = saturate(1.0 - n.y * 0.6) * fbm2(i.w.xz * 0.8 + i.w.y * 0.4);
			albedo = lerp(albedo, float3(0.78, 0.48, 0.28), dustP * 0.28);
		} else if (thP > 1.5 && thP < 2.5) {
			float mossP = saturate(n.y * 1.2 - 0.15) * smoothstep(0.38, 0.72, fbm2(i.w.xz * 1.2 + i.w.y * 0.5));
			albedo = lerp(albedo, float3(0.24, 0.46, 0.18), mossP * (1.0 - leaf) * 0.42);
		} else if (thP > 2.5 && thP < 3.5) {
			albedo = lerp(albedo, float3(0.90, 0.95, 1.0), saturate(n.y * 1.3 - 0.2) * 0.48);
			rough = lerp(rough, 0.14, saturate(n.y) * 0.45);
		} else if (thP > 3.5 && thP < 4.5) {
			float sandP = saturate(n.y * 0.8 + 0.2) * smoothstep(0.42, 0.78, fbm2(i.w.xz * 1.5));
			albedo = lerp(albedo, float3(0.88, 0.74, 0.46), sandP * 0.36);
		} else if (thP > 4.5 && thP < 5.5) {
			float soot = saturate(n.y * 0.6 + 0.4);
			albedo *= lerp(float3(0.88, 0.62, 0.52), float3(0.54, 0.46, 0.44), soot * 0.45);
		} else if (thP > 5.5 && thP < 6.5) {
			float damp = saturate(1.0 - i.w.y * 0.22);
			albedo = lerp(albedo, albedo * float3(0.56, 0.74, 0.48), damp * 0.35);
			rough = lerp(rough, 0.20, damp * 0.45);
		} else if (thP > 7.5 && thP < 8.5) {
			albedo = lerp(albedo, albedo * float3(0.46, 0.82, 0.96), 0.34);
			rough = lerp(rough, 0.22, 0.45);
		} else if (thP > 8.5 && thP < 9.5) {
			rough = lerp(rough, 0.16, saturate(n.y * 0.6 + 0.4) * 0.65);
		} else if (thP > 9.5 && thP < 11.5) {
			rough = lerp(rough, 0.22, 0.5);
			f0 = lerp(f0, float3(0.14, 0.16, 0.20), 0.45);
		} else if (thP > 11.5 && thP < 12.5) {
			albedo = lerp(albedo, albedo * float3(0.92, 0.86, 1.06), 0.32);
			rough = lerp(rough, 0.26, 0.4);
		} else if (thP > 12.5 && thP < 13.5) {
			albedo = lerp(albedo, albedo * float3(1.04, 0.96, 0.88), fresP * 0.35);
		} else if (thP > 13.5 && thP < 14.5) {
			albedo = lerp(albedo * 0.25, float3(0.7, 0.86, 1.0), fresP);
			rough = lerp(0.05, rough, 0.22);
			f0 = lerp(float3(0.06, 0.08, 0.11), f0, 0.3);
		} else if (thP > 14.5 && thP < 15.5) {
			albedo = lerp(albedo * float3(1.15, 1.02, 0.72), float3(1.0, 0.92, 0.66), fresP * 0.7);
			rough = lerp(0.08, rough, 0.35);
			f0 = lerp(float3(0.1, 0.08, 0.045), f0, 0.45);
		} else if (thP > 15.5) {
			float3 paint = lerp(float3(0.98, 0.78, 0.58), float3(0.58, 0.74, 0.46), saturate(n.y));
			albedo = lerp(albedo, paint, 0.58);
			albedo += float3(0.32, 0.18, 0.04) * fresP;
			rough = lerp(rough, 0.46, 0.55);
		}
	}
	float tier = StageTier();
	if (chipEdge > 0.01) {
		albedo = lerp(albedo, albedo * float3(0.42, 0.38, 0.34) + float3(0.08, 0.07, 0.06), chipEdge * 0.85);
		rough = lerp(rough, 0.88, chipEdge);
		nLit = normalize(nLit + float3(sin(i.w.x * 24.0), cos(i.w.y * 24.0), sin(i.w.z * 24.0)) * chipEdge * 0.45);
	}
	if (RainFilm() > 0.5 && !(FogColor.a > 4.5 && FogColor.a < 5.5)) {
		float wetP = saturate(n.y * 0.7 + 0.3);
		albedo *= lerp(1.0, 0.74, wetP);
		rough = lerp(rough, 0.10, wetP * (leaf > 0.5 ? 0.38 : 0.82));
		f0 = lerp(f0, float3(0.05, 0.055, 0.06), wetP);
	}
	if (FrostFilm() > 0.5 && n.y > 0.35 && !(FogColor.a > 4.5 && FogColor.a < 5.5)) {
		float snP = saturate((n.y - 0.35) * 2.2) * FrostFilm();
		albedo = lerp(albedo, float3(0.88, 0.93, 0.98), snP * 0.65);
		rough = lerp(rough, 0.18, snP * 0.5);
	}
	float sh = ShadowAt(i.w, n);
	float3 col = Lit(albedo, nLit, v, rough, f0, sh, 0);
	// 葉の逆光サブサーフェス透過と、火山・海底・遺跡の環境照り返し
	if (leaf > 0.35) {
		float backL = pow(saturate(dot(-normalize(LightDir.xyz), v)), 2.8);
		col += albedo * SunTint() * float3(1.05, 1.25, 0.62) * backL * leaf * (0.28 + 0.52 * sh);
	}
	if (FogColor.a > 4.5 && FogColor.a < 5.5) {
		float embP = saturate(1.0 - n.y * 0.9) * pow(1.0 - saturate(dot(nLit, v)), 2.0);
		col += float3(1.0, 0.34, 0.05) * embP * (0.20 + 0.12 * sin(Eye.w * 2.2 + i.w.x));
	} else if (FogColor.a > 7.5 && FogColor.a < 8.5) {
		col += float3(0.20, 0.85, 1.0) * CausAt(i.w.xz * 0.9, Eye.w) * saturate(n.y) * 0.24;
	}
	if (ColdAmt() > 0.35 && n.y > 0.35 && !(FogColor.a > 4.5 && FogColor.a < 5.5)) {
		float rimeP = Sparkle(i.w.xz + i.w.y, Eye.w, 16.0, 0.96) * saturate((n.y - 0.35) * 2.0);
		col += float3(0.86, 0.95, 1.0) * rimeP * ColdAmt() * 0.28;
	}
	float gloss = 0;
	if (tier > 1.5) {
		gloss = FloorGloss(FogColor.a, nLit.y, i.w.xz);
		ApplyReflect(col, nLit, v, i.w, rough, gloss * (leaf > 0.5 ? 0.35 : 0.82));
	}
	if (Q.x > 2.5) {
		float pore = fbm2(i.w.xz * 7.5 + i.w.y * 2.2);
		col *= 0.94 + pore * 0.1;
		col += SkyAmb.rgb * pow(1.0 - saturate(dot(nLit, v)), 3.0) * ThemeWet(FogColor.a) * 0.08;
	}
	if (Params.y > 8.5 && Params.y < 9.5) {
		float d = length(Eye.xyz - i.w);
		float fg = saturate((d - Fog.x) / max(0.01, Fog.y - Fog.x));
		col = lerp(col, FogColor.rgb, fg * fg * 0.25);
		return Emit(float4(col, Tint.a), i.w);
	}
	if (tier <= 1.5)
		gloss = FloorGloss(FogColor.a, nLit.y, i.w.xz);
	gloss *= leaf > 0.5 ? 0.35 : 0.82;
	MapFinish(col, albedo, n, nLit, v, i.w, rough, gloss, sh, leaf);
	col = lerp(col, float3(1.0, 0.85, 0.46), veilEdge * 0.85);
	return Emit(float4(GhostCol(FogAt(col, i.w)), GhostA(Tint.a)), i.w);
}

GOut PSO(PSIn i)
{
	if (Extra.x > 0.001) {
		float nz = fbm2(i.w.xz * 7. + i.w.y * 5.);
		clip(nz - (Extra.x * 1.1 - 0.05));
	}
	float oa = OutlineColor.a > 1.5 ? 1.0 : OutlineColor.a;
	return Emit(float4(lerp(OutlineColor.rgb, float3(1, 1, 1), Extra.y), oa * Tint.a), i.w);
}

GOut PSOV(PSIn i)
{
	// 移動・攻撃範囲。セル座標と世界座標の二重模様。タイル自体は透けて読める。
	float2 g = abs(i.uv - 0.5) * 2.;
	float edge = max(g.x, g.y);
	float t = Eye.w;
	float pulse = 0.92 + 0.08 * sin(t * 4.2 + (i.w.x + i.w.z) * 0.8);
	float2 cell = abs(frac(i.w.xz * 12.0) - 0.5);
	float hair = smoothstep(0.41, 0.49, max(cell.x, cell.y));
	float2 fine = abs(frac(i.w.xz * 28.0) - 0.5);
	float grain = smoothstep(0.45, 0.5, max(fine.x, fine.y)) * 0.32;
	float2 d2 = abs(frac(float2(i.w.x + i.w.z, i.w.x - i.w.z) * 5.0) - 0.5);
	float fil = smoothstep(0.45, 0.495, min(d2.x, d2.y)) * 0.25;
	float corner = smoothstep(0.68, 0.74, g.x) * smoothstep(0.68, 0.74, g.y);
	float border = smoothstep(0.89, 0.96, edge) * (1.0 - smoothstep(0.985, 1.0, edge));
	float innerLine = smoothstep(0.76, 0.81, edge) * (1.0 - smoothstep(0.82, 0.86, edge)) * 0.45;
	float inner = 0.24 + 0.16 * smoothstep(0.18, 0.9, edge);
	float a = (inner + hair * 0.2 + grain + fil + innerLine + border * 0.88 + corner * border * 0.25) * i.c.a * Tint.a * pulse;
	float3 c = i.c.rgb * Tint.rgb * (0.84 + hair * 0.26 + fil * 0.35 + (border + innerLine) * 0.58);
	if (Params.y > 0.5) {
		float cnr = step(0.7, g.x) * step(0.7, g.y);
		float frame = smoothstep(0.89, 0.95, edge) * (1.0 - smoothstep(0.985, 1.0, edge));
		a = (frame * (0.72 + cnr * 0.28) + hair * 0.1 + fil * 0.12) * i.c.a * Tint.a;
		c = i.c.rgb * Tint.rgb * (1.16 + cnr * 0.28 + hair * 0.22);
	}
	return Emit(float4(c, saturate(a)), i.w);
}

struct HIn { float2 p : POSITION; float2 uv : TEXCOORD0; float4 c : COLOR0; float4 p0 : TEXCOORD1; float4 p1 : TEXCOORD2; };
struct HOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; float4 c : TEXCOORD1; float4 p0 : TEXCOORD2; float4 p1 : TEXCOORD3; };
HOut VSH(HIn v)
{
	HOut o;
	o.pos = float4(v.p.x * Screen.z * 2. - 1., 1. - v.p.y * Screen.w * 2., 0, 1);
	o.uv = v.uv; o.c = v.c; o.p0 = v.p0; o.p1 = v.p1;
	return o;
}
float4 PSH(HOut i) : SV_Target
{
	// テクスチャは乗算済みα（D2D）。ブレンドは ONE / INV_SRC_ALPHA
	float4 t = Tex.Sample(SL, i.uv);
	return float4(t.rgb * i.c.rgb * i.c.a, t.a * i.c.a);
}

struct PIn { float3 p : POSITION; float3 uvs : TEXCOORD0; float4 c : COLOR0; };
struct POut { float4 pos : SV_POSITION; float3 uvs : TEXCOORD0; float4 c : TEXCOORD1; };
struct PinP { float3 p : POSITION; float4 vel : TEXCOORD0; float4 sz : TEXCOORD1; float4 c : COLOR0; };
PinP VSPT(PinP v) { return v; }
[maxvertexcount(6)]
void GSP(point PinP i[1], inout TriangleStream<POut> s)
{
	if (i[0].sz.x < 0.0008 || i[0].c.a < 0.012) return;
	float3 right = float3(World._11, World._12, World._13);
	float3 up = float3(World._21, World._22, World._23);
	float3 fwd = float3(World._31, World._32, World._33);
	float3 pos = i[0].p;
	float3 vel = i[0].vel.xyz;
	float stretch = i[0].vel.w;
	float sz = max(i[0].sz.x, 0);
	float shape = i[0].sz.y;
	float3 ax = right * sz;
	float3 ay = up * sz;
	if (shape > 9.5) {
		// 地面・水面に落ちた雫が作る水平3D波紋リング
		ax = float3(sz, 0.0, 0.0);
		ay = float3(0.0, 0.0, sz);
	} else if (shape > 8.5) {
		// キャラ・裾から伝い落ちる繊細な半透明水滴（過剰に伸びた白い札にならず、自然な小粒涙滴にする）
		float sp = length(vel);
		float3 vd = sp > 0.02 ? (vel / sp) : float3(0.0, -1.0, 0.0);
		float3 side = cross(vd, fwd);
		float sl = length(side);
		side = sl > 0.001 ? (side / sl) : right;
		ay = vd * (sz * 1.10 + min(sp * stretch * 0.42, sz * 1.25));
		ax = side * (sz * 0.80);
	} else if (shape > 7.5) {
		float ang = i[0].sz.z;
		float ca = cos(ang), sa = sin(ang);
		float3 rx = right * ca + up * sa;
		float3 ry = up * ca - right * sa;
		ax = rx * (sz * 0.38);
		ay = ry * (sz * 1.35);
	} else if (stretch > 0) {
		float sp = length(vel);
		if (sp > 0.001) {
			float3 vd = vel / sp;
			float3 side = cross(vd, fwd);
			float sl = length(side);
			if (sl > 0.001) side /= sl;
			ay = vd * (sz + sp * stretch);
			ax = side * (sz * 0.5);
		}
	}
	float3 corn[4] = { pos - ax - ay, pos - ax + ay, pos + ax + ay, pos + ax - ay };
	float2 uv[4] = { float2(0, 1), float2(0, 0), float2(1, 0), float2(1, 1) };
	[unroll] for (int t = 0; t < 3; t++) {
		POut o;
		o.pos = mul(float4(corn[t], 1), VP);
		o.uvs = float3(uv[t], shape);
		o.c = i[0].c;
		s.Append(o);
	}
	s.RestartStrip();
	int tri[3] = { 0, 2, 3 };
	[unroll] for (int u = 0; u < 3; u++) {
		POut o;
		o.pos = mul(float4(corn[tri[u]], 1), VP);
		o.uvs = float3(uv[tri[u]], shape);
		o.c = i[0].c;
		s.Append(o);
	}
}

POut VSP(PIn v)
{
	POut o;
	o.pos = mul(mul(float4(v.p, 1), World), VP);
	o.uvs = v.uvs; o.c = v.c;
	return o;
}
GOut PSP(POut i)
{
	float2 q = i.uvs.xy * 2. - 1.;
	float r = length(q);
	float shape = i.uvs.z;
	float a;
	float3 rgb = i.c.rgb;
	if (shape < 0.5) {
		float nP = vnoise(q * 3.4 + Eye.w * 1.4);
		a = saturate(1. - r + (nP - 0.5) * 0.18);
		a *= a;
	} else if (shape < 1.5) {
		float ang = atan2(q.y, q.x);
		float rip = sin(ang * 6.0 + Eye.w * 5.0) * 0.035;
		float ring1 = saturate(1. - abs(r - (0.72 + rip)) * 6.0);
		float ring2 = saturate(1. - abs(r - 0.52) * 9.0) * 0.45;
		a = max(ring1, ring2);
		rgb = lerp(rgb, float3(1, 0.96, 0.88), ring1 * 0.35);
	} else if (shape < 2.5) {
		float s = saturate(1. - abs(q.x * q.y) * 20.) * saturate(1. - r);
		float diag = saturate(1. - abs((q.x + q.y) * (q.x - q.y)) * 14.) * saturate(1. - r * 1.25) * 0.55;
		a = max(max(s, diag), saturate(1. - r * 2.1));
		rgb = lerp(rgb, float3(1, 1, 1), saturate(1. - r * 2.4) * 0.65);
	} else if (shape < 3.5) {
		a = saturate(1. - abs(q.y) * 1.15) * saturate(1. - abs(q.x));
		rgb = lerp(rgb, float3(1, 0.98, 0.92), saturate(1. - abs(q.x) * 2.8) * 0.55);
	} else if (shape < 4.5) {
		float arc = saturate(1. - abs(r - 0.78) * 6.8) * step(-0.08, q.y) * saturate((q.y + 0.08) * 3.2);
		float inner = saturate(1. - abs(r - 0.78) * 16.0) * step(0, q.y);
		a = arc;
		rgb = lerp(rgb, float3(1, 1, 1), inner * 0.55);
	} else if (shape < 5.5) {
		float turb = sin(q.y * 9.0 - Eye.w * 12.0 + q.x * 4.0) * 0.10;
		float tongue = saturate(1. - abs(q.x + turb) * (1.35 + max(q.y, 0) * 2.1));
		a = tongue * saturate(0.90 - q.y) * step(-1.0, q.y);
		float coreF = saturate(1. - length(q * float2(1.8, 1.2) + float2(0, 0.35)));
		rgb = lerp(rgb, float3(1.0, 0.95, 0.62), coreF * 0.75);
	} else if (shape < 6.5) {
		float jag = q.x - (sin(q.y * 22.0 + Eye.w * 16.0) * 0.22 + sin(q.y * 52.0 - Eye.w * 28.0) * 0.08);
		float coreB = saturate(1. - abs(jag) * 14.0);
		a = saturate(1. - abs(jag) * 5.2) * saturate(1. - abs(q.y));
		rgb = lerp(rgb, float3(0.94, 0.98, 1.0), coreB * 0.85);
	} else if (shape < 7.5) {
		float hx = abs(q.x) * 0.866 + abs(q.y) * 0.5;
		float d = max(hx, abs(q.y));
		a = saturate((0.92 - d) * 6.5);
		float facet = saturate(1.0 - abs(d - 0.62) * 8.0);
		rgb = lerp(rgb, float3(1, 1, 1), facet * 0.55);
	} else if (shape < 8.5) {
		float along = saturate(q.y * 0.5 + 0.5);
		float halfW = lerp(0.58, 0.045, along * along);
		float barbs = saturate(1.0 - abs(q.x) / max(halfW, 0.02));
		float shaft = saturate(1.0 - abs(q.x) * 16.0) * saturate(1.05 - abs(q.y));
		a = max(shaft, barbs * saturate(1.02 - abs(q.y)));
	} else if (shape < 9.5) {
		// shape 9: 内部が透き通った本物の半透明水滴（中央はほぼ無色透明で下地が透け、繊細なフレネル輪郭と小さな一点ハイライトだけが光る）
		float tailT = saturate(q.y * 0.5 + 0.5);
		float halfW = lerp(0.84, 0.14, pow(tailT, 1.40));
		float2 td = float2(q.x / max(halfW, 0.08), (q.y + 0.15) * 0.94);
		float d2 = dot(td, td);
		float mask = saturate((1.0 - d2) * 3.6);
		float nz = sqrt(max(1.0 - min(d2, 1.0), 0.0));
		float glint = pow(saturate(nz * 0.74 - td.x * 0.36 + td.y * 0.44), 34.0);
		float caustic = pow(saturate(-td.y * 0.88 + 0.18), 2.2) * saturate(1.0 - d2) * 0.22;
		float rimD = pow(1.0 - nz, 3.8);
		// 中央透過（0.03）＋薄いメニスカス縁＋極小ハイライトで、白い紙片にならない澄んだ水滴にする
		float transE = 0.03 + rimD * 0.34 + caustic + glint * 0.95;
		a = mask * saturate(transE);
		rgb = lerp(rgb * 0.82, float3(0.97, 0.99, 1.0), saturate(glint * 1.6 + rimD * 0.35));
	} else {
		// shape 10: 地面に着水した雫の水平二重波紋リング（半透明の水紋）
		float ring1 = saturate(1.0 - abs(r - 0.80) * 8.5) * 0.48;
		float ring2 = saturate(1.0 - abs(r - 0.46) * 10.5) * 0.26;
		a = max(ring1, ring2);
		rgb = lerp(rgb * 0.85, float3(0.92, 0.97, 1.0), ring1 * 0.65);
	}
	float hot = saturate(1. - r);
	float glow = (shape < 7.5) ? (1. + hot * hot * 0.85) : 1.0;
	return EmitZ(float4(rgb * (a * i.c.a) * glow, a * i.c.a), 0.22);
}

struct QOut { float4 pos : SV_POSITION; float2 uv : TEXCOORD0; };
QOut VSQ(uint id : SV_VertexID)
{
	QOut o;
	float2 p = float2((id << 1) & 2, id & 2);
	o.pos = float4(p * float2(2, -2) + float2(-1, 1), 1, 1);
	o.uv = p;
	return o;
}
// 空の天井と、盤面の下に広がる奈落。すべてカメラの視線 rd の世界座標で描く。
void AbyssAndSky(inout float3 c, float3 rd, float ths, float t, float gust)
{
	float yaw = atan2(rd.x, rd.z);
	float up = saturate(rd.y * 2.2 + 0.15);
	float down = saturate(-rd.y * 2.4 + 0.2);
	float rim = exp(-abs(rd.y) * 5.5);
	float2 skyXZ = rd.xz / max(abs(rd.y) + 0.16, 0.16) * 14.0;
	float2 pit1 = PlaneXZ(rd, -8.0, 0.09) * 0.14;
	float2 pit2 = PlaneXZ(rd, -22.0, 0.09) * 0.07;
	float2 pit3 = PlaneXZ(rd, -44.0, 0.09) * 0.035;
	[branch] if (ths < 0.5) {
		[branch] if (up > 0.001) {
			float c1 = fbmSky(skyXZ * 0.22 + float2(-t * (0.18 + gust * 0.22), t * 0.04));
			float c2 = vnoise(skyXZ * 0.52 + float2(-t * 0.32, -t * 0.08) + 3.1);
			float cloud = smoothstep(0.36, 0.76, c1 * 0.6 + c2 * 0.5);
			c = lerp(c, float3(0.98, 0.99, 1.0), cloud * up * 0.55);
		}
		[branch] if (down > 0.001) {
			float sea1 = fbmSky(pit1 + float2(-t * 0.25, t * 0.08));
			float sea2 = vnoise(pit2 * 1.8 + float2(-t * 0.14, -t * 0.05));
			float billow = smoothstep(0.3, 0.74, sea1 * 0.6 + sea2 * 0.5);
			float3 abyss = lerp(float3(0.32, 0.52, 0.74), float3(0.88, 0.95, 1.0), billow);
			float shaft = pow(0.5 + 0.5 * sin(yaw * 9.0 - t * 0.35 + sea1 * 3.0), 8.0);
			abyss += float3(1.0, 0.96, 0.78) * shaft * 0.28;
			c = lerp(c, abyss, down * 0.88);
		}
		c += float3(0.85, 0.94, 1.0) * rim * 0.22;
	} else if (ths < 1.5) {
		if (rim > 0.001) {
			float mesa = fbmSky(float2(yaw * 3.5, 1.2)) * 0.18;
			float ridge = smoothstep(mesa + 0.06, mesa - 0.02, abs(rd.y + 0.04));
			c = lerp(c, float3(0.36, 0.16, 0.08), ridge * rim * 0.65);
		}
		[branch] if (down > 0.001) {
			float d1 = fbmSky(pit1 * 1.4 - float2(t * 0.38, t * 0.12));
			float d2 = fbmSky(pit2 * 2.6 + float2(t * 0.22, -t * 0.18));
			float strata = 0.5 + 0.5 * sin(rd.y * 48.0 + d1 * 5.0);
			float3 gorge = lerp(float3(0.18, 0.07, 0.03), float3(0.78, 0.38, 0.16), saturate(d1 * 0.7 + strata * 0.35));
			gorge += float3(1.0, 0.58, 0.22) * pow(saturate(d2), 2.4) * 0.42;
			c = lerp(c, gorge, down * 0.9);
		}
		c += float3(1.0, 0.56, 0.24) * rim * 0.28;
	} else if (ths < 2.5) {
		float can = fbmSky(skyXZ * 0.38 + float2(t * 0.04, 0));
		float ray = pow(0.5 + 0.5 * sin(yaw * 14.0 + can * 2.5 - t * 0.18), 10.0);
		c += float3(0.72, 1.0, 0.45) * ray * (up + rim * 0.6) * 0.32;
		[branch] if (down > 0.001) {
			float2 rv1 = VoronoiGap(pit1 * 2.2);
			float2 rv2 = VoronoiGap(pit2 * 3.4 + 1.7);
			float roots = (1.0 - smoothstep(0.02, 0.09, rv1.y)) + (1.0 - smoothstep(0.025, 0.1, rv2.y)) * 0.6;
			float mist = fbmSky(pit1 * 1.2 + float2(t * 0.12, -t * 0.09));
			float2 sp = floor(pit1 * 9.0 + float2(0, t * 0.8));
			float fly = step(0.95, hash21(sp)) * (0.5 + 0.5 * sin(t * 4.0 + hash21(sp) * 20.0));
			float3 deep = lerp(float3(0.03, 0.1, 0.05), float3(0.16, 0.42, 0.22), mist);
			deep = lerp(deep, float3(0.22, 0.16, 0.09), saturate(roots) * 0.65);
			deep += float3(0.62, 1.0, 0.38) * (ray * 0.22 + fly * 0.65);
			c = lerp(c, deep, down * 0.92);
		}
	} else if (ths < 3.5) {
		[branch] if (up > 0.001) {
			float2 ap = float2(yaw * 2.2 + t * 0.06, rd.y * 3.4);
			float a1 = fbmSky(ap + float2(0, fbmSky(ap * 1.8) * 0.8));
			float a2 = fbmSky(ap * 2.1 - float2(t * 0.04, 1.7));
			float aur = pow(saturate(a1 * 0.62 + a2 * 0.52), 1.4) * up;
			c += lerp(float3(0.12, 0.92, 0.58), float3(0.38, 0.45, 1.0), a2) * aur * 0.55;
		}
		[branch] if (down > 0.001) {
			float2 cv1 = VoronoiGap(pit1 * 2.6);
			float2 cv2 = VoronoiGap(pit2 * 4.0);
			float rift = (1.0 - smoothstep(0.015, 0.07, cv1.y)) + (1.0 - smoothstep(0.02, 0.08, cv2.y)) * 0.65;
			float3 crev = lerp(float3(0.03, 0.09, 0.18), float3(0.22, 0.58, 0.86), fbmSky(pit1 * 1.6));
			crev += float3(0.55, 0.88, 1.0) * saturate(rift) * 0.62;
			c = lerp(c, crev, down * 0.92);
		}
	} else if (ths < 4.5) {
		float mir = (up > 0.001) ? fbmSky(float2(yaw * 4.0 - t * 0.22, rd.y * 12.0)) : 0.0;
		c += float3(1.0, 0.78, 0.38) * (rim * 0.32 + mir * up * 0.16);
		[branch] if (down > 0.001) {
			float w1 = fbmSky(pit1 * 1.8 - float2(t * 0.55, t * 0.18));
			float w2 = fbmSky(pit2 * 3.2 - float2(t * 0.85, -t * 0.24));
			float swirl = sin(atan2(pit1.y, pit1.x) * 3.0 + length(pit1) * 1.4 - t * 1.6) * 0.5 + 0.5;
			float3 sea = lerp(float3(0.26, 0.16, 0.06), float3(0.88, 0.66, 0.32), saturate(w1 * 0.65 + w2 * 0.45));
			sea += float3(1.0, 0.82, 0.42) * pow(swirl * w1, 2.0) * 0.38;
			c = lerp(c, sea, down * 0.9);
		}
	} else if (ths < 5.5) {
		if (up + rim > 0.001) {
			float ash = saturate(fbmSky(skyXZ * 0.35 - float2(t * 0.12, t * 0.28)));
			c = lerp(c, float3(0.14, 0.05, 0.03), ash * up * 0.55);
			c += float3(1.0, 0.3, 0.04) * pow(ash, 2.4) * (up * 0.35 + rim * 0.45);
		}
		[branch] if (down > 0.001) {
			float2 mv1 = VoronoiGap(pit1 * 1.9 + float2(t * 0.05, -t * 0.03));
			float2 mv2 = VoronoiGap(pit2 * 3.4 - float2(t * 0.08, t * 0.04));
			float vein1 = 1.0 - smoothstep(0.015, 0.09, mv1.y);
			float vein2 = 1.0 - smoothstep(0.018, 0.08, mv2.y);
			float3 cald = float3(0.07, 0.02, 0.01);
			cald += float3(1.0, 0.28, 0.02) * vein1 * 1.15;
			cald += float3(1.0, 0.65, 0.12) * vein2 * 0.65;
			cald += float3(1.0, 0.22, 0.02) * pow(saturate(fbmSky(pit3 * 2.0 - t * 0.2)), 2.2) * 0.55;
			c = lerp(c, cald, down * 0.95);
		}
	} else if (ths < 6.5) {
		[branch] if (up + rim > 0.001) {
			float gas = fbmSky(skyXZ * 0.32 + CurlSky(skyXZ * 0.18 + t * 0.05) * 0.6);
			c += float3(0.38, 0.88, 0.28) * pow(gas, 2.0) * (up * 0.28 + rim * 0.35);
		}
		[branch] if (down > 0.001) {
			float m1 = fbmSky(pit1 * 1.5 + CurlSky(pit1 * 0.8 + t * 0.1));
			float m2 = fbmSky(pit2 * 2.8 - float2(t * 0.16, t * 0.12));
			float2 wc = floor(pit1 * 4.5);
			float2 wf = frac(pit1 * 4.5) - 0.5 - (hash22(wc) - 0.5) * 0.4;
			float orb = exp(-dot(wf, wf) * 18.0) * step(0.72, hash21(wc)) * (0.5 + 0.5 * sin(t * 2.4 + hash21(wc) * 16.0));
			float3 bog = lerp(float3(0.03, 0.08, 0.03), float3(0.22, 0.48, 0.16), saturate(m1 * 0.65 + m2 * 0.45));
			bog += float3(0.48, 1.0, 0.35) * orb * 0.95;
			c = lerp(c, bog, down * 0.92);
		}
	} else if (ths < 7.5) {
		[branch] if (down > 0.001) {
			float r = length(pit1);
			float a = atan2(pit1.y, pit1.x);
			float ring1 = exp(-abs(frac(r * 0.35 - t * 0.05) - 0.5) * 22.0);
			float ring2 = exp(-abs(frac(r * 0.7 + t * 0.04) - 0.5) * 26.0);
			float glyph = step(0.65, sin(a * 12.0 + floor(r * 0.7) * 2.3 + t * 0.4));
			float3 sanc = lerp(float3(0.04, 0.05, 0.12), float3(0.14, 0.22, 0.44), fbmSky(pit2 * 1.6));
			sanc += float3(0.45, 0.78, 1.0) * (ring1 * 0.55 + ring2 * glyph * 0.75);
			c = lerp(c, sanc, down * 0.92);
		}
		float skyR = exp(-abs(rd.y - 0.32) * 18.0) * (0.5 + 0.5 * sin(yaw * 8.0 - t * 0.3));
		c += float3(0.45, 0.72, 1.0) * skyR * up * 0.38;
	} else if (ths < 8.5) {
		[branch] if (up + rim > 0.001) {
			float2 cp = skyXZ * 0.42 + float2(t * 0.14, -t * 0.09);
			float ca = CausAt(cp * 0.6, t * 0.8);
			float shaft = pow(0.5 + 0.5 * sin(yaw * 10.0 + fbmSky(cp) * 3.0 - t * 0.25), 8.0);
			c += float3(0.2, 0.75, 1.0) * (ca * 0.38 + shaft * 0.32) * (up + rim * 0.5);
		}
		[branch] if (down > 0.001) {
			float2 bc1 = floor(pit1 * 6.0);
			float2 bc2 = floor(pit2 * 11.0);
			float b1 = exp(-length(frac(pit1 * 6.0) - 0.5) * 9.0) * step(0.74, hash21(bc1));
			float b2 = exp(-length(frac(pit2 * 11.0) - 0.5) * 10.0) * step(0.78, hash21(bc2));
			float3 trench = lerp(float3(0.01, 0.05, 0.12), float3(0.04, 0.24, 0.42), fbmSky(pit1 * 1.2 + t * 0.08));
			trench += float3(0.15, 0.95, 0.82) * (b1 * 0.75 + b2 * 0.55);
			trench += float3(0.22, 0.68, 1.0) * CausAt(pit1 * 0.8, t) * 0.28;
			c = lerp(c, trench, down * 0.94);
		}
	} else if (ths < 9.5) {
		float3 bow = lerp(float3(1, 0.38, 0.38), lerp(float3(0.38, 1, 0.52), float3(0.38, 0.58, 1), saturate(rd.y * 3.0 + 0.8)), saturate(rd.y * 2.0 + 0.5));
		[branch] if (down > 0.001) {
			float fall = fbmSky(float2(yaw * 18.0, rd.y * 6.0 - t * 1.8));
			float sheet = pow(0.5 + 0.5 * sin(yaw * 22.0 + fall * 2.0), 4.0);
			float mist = fbmSky(pit1 * 1.4 - float2(0, t * 0.65));
			float bowA = exp(-pow((rd.y + 0.18) * 5.5, 2.0));
			float3 plunge = lerp(float3(0.14, 0.32, 0.48), float3(0.82, 0.94, 1.0), saturate(mist * 0.65 + sheet * 0.45));
			plunge += bow * bowA * 0.38;
			c = lerp(c, plunge, down * 0.9);
		}
		c += bow * exp(-pow((rd.y - 0.18) * 6.0, 2.0)) * up * 0.28;
	} else if (ths < 10.5) {
		float3 sd = normalize(rd);
		float2 u1 = float2(atan2(sd.x, sd.z) * 1.8, sd.y * 2.4);
		float n1 = fbmSky(u1 + t * 0.02);
		float n2 = fbmSky(u1 * 2.3 - t * 0.015 + 3.4);
		float neb = smoothstep(0.28, 0.78, n1 * 0.58 + n2 * 0.52);
		float3 cosmos = float3(0.02, 0.02, 0.06);
		cosmos += lerp(float3(0.55, 0.12, 0.88), float3(0.12, 0.58, 1.0), n2) * neb * 0.72;
		float2 sg1 = float2(yaw * 95.0, rd.y * 140.0);
		float2 sg2 = float2(yaw * 210.0, rd.y * 310.0);
		float h1 = hash21(floor(sg1));
		float h2 = hash21(floor(sg2));
		float s1 = step(0.986, h1) * saturate(1.0 - length(frac(sg1) - 0.5) * 5.0) * (0.65 + 0.35 * sin(t * 2.2 + h1 * 40.0));
		float s2 = step(0.990, h2) * saturate(1.0 - length(frac(sg2) - 0.5) * 5.8);
		float3 sc1 = lerp(float3(0.76, 0.88, 1.0), float3(1.0, 0.88, 0.72), frac(h1 * 17.3));
		float3 sc2 = lerp(float3(0.86, 0.94, 1.0), float3(1.0, 0.76, 0.86), frac(h2 * 13.1));
		cosmos += sc1 * s1 + sc2 * s2 * 0.85;
		float ringArc = exp(-abs(rd.y - sin(yaw * 1.4 + 0.5) * 0.24 - 0.14) * 24.0);
		cosmos += float3(0.55, 0.76, 1.0) * ringArc * up * 0.28;
		if (down > 0.001) {
			float vortex = exp(-abs(length(pit1) * 0.18 - 1.2) * 2.5) * fbmSky(pit1 * 0.8 - t * 0.2);
			cosmos += float3(0.42, 0.78, 1.0) * vortex * down * 0.62;
		}
		c = lerp(c, cosmos, saturate(up * 0.75 + down * 0.96));
	} else if (ths < 11.5) {
		[branch] if (down > 0.001) {
			float2 g1 = abs(frac(pit1 * 2.0) - 0.5);
			float2 g2 = abs(frac(pit2 * 4.0) - 0.5);
			float strut1 = smoothstep(0.43, 0.49, max(g1.x, g1.y));
			float strut2 = smoothstep(0.45, 0.495, max(g2.x, g2.y));
			float pulse1 = step(0.75, hash21(floor(pit1 * 2.0))) * (0.4 + 0.6 * sin(t * 3.0 + hash21(floor(pit1 * 2.0)) * 12.0));
			float scan = pow(0.5 + 0.5 * sin(pit1.x * 1.5 + pit1.y * 1.5 - t * 2.2), 8.0);
			float3 core = float3(0.03, 0.05, 0.09);
			core += float3(0.18, 0.72, 0.95) * (strut1 * 0.55 + strut2 * 0.45 + scan * 0.35);
			core += float3(1.0, 0.48, 0.14) * pulse1 * strut1 * 0.85;
			c = lerp(c, core, down * 0.94);
		}
		float2 sg = abs(frac(skyXZ * 0.45) - 0.5);
		c += float3(0.22, 0.82, 1.0) * smoothstep(0.46, 0.495, max(sg.x, sg.y)) * up * 0.32;
	} else if (ths < 12.5) {
		[branch] if (down > 0.001) {
			float2 a1 = abs(frac(pit1 * 1.5) - 0.5);
			float arch = smoothstep(0.42, 0.49, max(a1.x, a1.y));
			float rose = exp(-abs(length(frac(pit1 * 0.5) - 0.5) - 0.32) * 28.0);
			float candle = step(0.84, hash21(floor(pit1 * 3.0))) * exp(-length(frac(pit1 * 3.0) - 0.5) * 9.0);
			float3 nave = lerp(float3(0.06, 0.03, 0.11), float3(0.24, 0.12, 0.38), fbmSky(pit2 * 1.4));
			nave += float3(0.78, 0.52, 1.0) * (arch * 0.48 + rose * 0.65);
			nave += float3(1.0, 0.76, 0.34) * candle * 0.9;
			c = lerp(c, nave, down * 0.94);
		}
	} else if (ths < 13.5) {
		[branch] if (down > 0.001) {
			float2 l1 = pit1 * 1.8 + float2(sin(t * 0.25), cos(t * 0.2)) * 0.4;
			float2 l2 = pit2 * 3.2 - float2(cos(t * 0.18), sin(t * 0.22)) * 0.5;
			float2 c1 = floor(l1), c2 = floor(l2);
			float2 f1 = frac(l1) - 0.5 - (hash22(c1) - 0.5) * 0.4;
			float2 f2 = frac(l2) - 0.5 - (hash22(c2) - 0.5) * 0.4;
			float o1 = exp(-dot(f1, f1) * 16.0) * step(0.55, hash21(c1));
			float o2 = exp(-dot(f2, f2) * 18.0) * step(0.58, hash21(c2));
			float3 sea = lerp(float3(0.06, 0.05, 0.14), float3(0.22, 0.18, 0.38), fbmSky(pit1 * 0.9 + t * 0.05));
			sea += float3(1.0, 0.74, 0.32) * (o1 * 1.05 + o2 * 0.75);
			c = lerp(c, sea, down * 0.94);
		}
		if (up > 0.001) {
			float2 sL = skyXZ * 0.45 + float2(t * 0.06, -t * 0.03);
			float2 sc = floor(sL);
			float2 sf = frac(sL) - 0.5 - (hash22(sc) - 0.5) * 0.4;
			float skyOrb = exp(-dot(sf, sf) * 16.0) * step(0.58, hash21(sc));
			c += float3(1.0, 0.74, 0.34) * skyOrb * up * 0.65;
		}
	} else if (ths < 14.5) {
		if (down > 0.001) {
			float fres = pow(saturate(down * 0.65 + 0.2), 1.4);
			float2 mv = VoronoiGap(pit1 * 1.9);
			float2 mv2 = VoronoiGap(pit2 * 3.1 + 1.4);
			float facet = hash21(floor(pit1 * 1.9));
			float edgeM = (1.0 - smoothstep(0.015, 0.075, mv.y)) + (1.0 - smoothstep(0.02, 0.08, mv2.y)) * 0.5;
			float3 prism = lerp(float3(0.55, 0.82, 1.0), float3(0.94, 0.72, 1.0), 0.5 + 0.5 * sin(facet * 11.0 + t * 0.7));
			float3 crystal = lerp(float3(0.06, 0.10, 0.16), float3(0.74, 0.88, 1.0), fres);
			crystal += prism * (saturate(edgeM) * 0.55 + pow(saturate(sin(facet * 9.0 + pit1.x * 4.0 + t * 0.4)), 6.0) * 0.42);
			c = lerp(c, crystal, down * 0.92);
		}
		float barrier = exp(-abs(frac(pit1.y * 1.4 + t * 0.015) - 0.5) * 18.0);
		c += float3(0.72, 0.90, 1.0) * barrier * up * 0.48;
	} else if (ths < 15.5) {
		float cl1 = smoothstep(0.28, 0.74, fbmSky(pit1 * 0.55 - float2(t * 0.08, t * 0.03)));
		float cl2 = smoothstep(0.32, 0.76, fbmSky(pit2 * 0.95 - float2(t * 0.04, -t * 0.02)));
		float cloud = saturate(cl1 * 0.65 + cl2 * 0.50);
		float3 sky = lerp(float3(0.98, 0.70, 0.36), float3(1.0, 0.96, 0.84), cloud);
		float fres = pow(saturate(0.25 + down * 0.8), 1.6);
		sky = lerp(sky, float3(1.0, 0.92, 0.64), fres * 0.48);
		float shell = exp(-abs(length(frac(pit1 * 0.35) - 0.5) - 0.32) * 12.0);
		float rayH = pow(0.5 + 0.5 * sin(yaw * 8.0 + t * 0.12), 10.0);
		c = lerp(c, sky, saturate(up * 0.72 + down * 0.92));
		c += float3(1.0, 0.88, 0.52) * (shell * 0.42 + rayH * (up + rim) * 0.30);
	} else {
		if (down > 0.001) {
			float paint = fbmSky(pit1 * 0.45 - float2(t * 0.04, t * 0.02));
			float paint2 = fbmSky(pit2 * 0.9 + float2(t * 0.02, -t * 0.03));
			float3 book = lerp(float3(0.98, 0.76, 0.56), float3(0.60, 0.52, 0.84), paint);
			book = lerp(book, float3(0.96, 0.90, 0.76), paint2 * 0.48);
			c = lerp(c, book, down * 0.88);
		}
		float2 lc = floor(pit1 * 1.1);
		float2 lf = frac(pit1 * 1.1) - 0.5 - (hash22(lc) - 0.5) * 0.35;
		float lh = hash21(lc);
		float lamp = exp(-dot(lf, lf) * 16.0) * step(0.68, lh) * (0.7 + 0.3 * sin(t * 2.0 + lh * 15.0));
		c += lerp(float3(1.0, 0.78, 0.42), float3(1.0, 0.70, 0.86), frac(lh * 5.7)) * lamp * (0.42 + up * 0.42);
	}
	// 全17ステージ共通: 地平線のMie前方散乱グローと奈落最深部の空気遠近グラデーション
	float sunMie = pow(saturate(dot(rd, normalize(LightDir.xyz))), 4.5);
	c += SunTint() * sunMie * rim * (0.26 + 0.08 * gust);
	float deepVoid = smoothstep(-0.08, -0.68, rd.y);
	c = lerp(c, c * 0.72 + FogColor.rgb * 0.16, deepVoid * 0.42);
	// 水没ステージ(Flood.y > 0.5): 奈落を消し、水平線の彼方まで切れ目なく続く大海原／水中空間を描く
	[branch] if (Flood.y > 0.5) {
		float3 L = normalize(LightDir.xyz);
		float3 sunC = SunTint();
		if (Eye.y >= Flood.x - 0.02) {
			float seaMask = smoothstep(0.012, -0.018, rd.y);
			if (seaMask > 0.001) {
				float distSea = max(0.8, Eye.y - Flood.x) / max(-rd.y, 0.0022);
				float2 seaP = Eye.xz + rd.xz * min(distSea, 2200.0);
				float w1 = fbmSky(seaP * 0.055 - float2(t * 0.22, t * 0.08));
				float w2 = vnoise(seaP * 0.16 + float2(-t * 0.34, t * 0.14));
				float swell = saturate(w1 * 0.62 + w2 * 0.48);
				float3 seaN = normalize(float3((w1 - 0.5) * 0.32, 1.0, (w2 - 0.5) * 0.32));
				float fres = pow(1.0 - saturate(-rd.y), 4.0);
				float3 baseSea = lerp(float3(0.04, 0.21, 0.38), float3(0.12, 0.48, 0.70), swell);
				float3 skyRef = lerp(c, lerp(FogColor.rgb, SkyAmb.rgb, 0.72), 0.55);
				float3 ocean = lerp(baseSea, skyRef, fres * 0.80);
				float3 H = normalize(L - rd);
				float glint = pow(saturate(dot(seaN, H)), 84.0) * (1.0 - smoothstep(900.0, 2200.0, distSea) * 0.55);
				float glintWide = pow(saturate(dot(seaN, H)), 14.0);
				float whitecap = smoothstep(0.68, 0.88, swell) * (1.0 - smoothstep(260.0, 1200.0, distSea));
				ocean += sunC * (glint * 1.35 + glintWide * 0.16);
				ocean += float3(0.90, 0.97, 1.0) * whitecap * 0.34;
				float hzMist = exp(rd.y * 22.0);
				ocean = lerp(ocean, lerp(c, FogColor.rgb + sunC * sunMie * 0.25, 0.55), hzMist * 0.68);
				c = lerp(c, ocean, seaMask);
			}
		} else {
			// 視点が水中: 水平線まで広がる深い海中ボリューム＋頭上のスネルの窓＋海中ゴッドレイ
			float snellWin = smoothstep(0.42, 0.72, rd.y);
			float shaft = pow(0.5 + 0.5 * sin(yaw * 11.0 + fbmSky(rd.xz * 2.8 + t * 0.08) * 2.6 - t * 0.24), 7.0);
			float causSky = CausAt(skyXZ * 0.28 + float2(t * 0.09, -t * 0.06), t * 0.95);
			float3 pelagic = lerp(float3(0.02, 0.12, 0.24), float3(0.08, 0.38, 0.58), saturate(rd.y * 0.75 + 0.48));
			pelagic += float3(0.28, 0.80, 1.0) * sunC * shaft * saturate(rd.y + 0.55) * 0.36;
			pelagic += float3(0.36, 0.88, 1.0) * causSky * saturate(rd.y * 1.4 + 0.15) * 0.34;
			float3 overSky = lerp(c * float3(0.76, 0.94, 1.05), sunC * 1.25, pow(saturate(dot(rd, L)), 6.0) * 0.45);
			overSky += float3(0.55, 0.92, 1.0) * causSky * 0.28;
			float snellRim = exp(-pow((rd.y - 0.54) * 7.5, 2.0));
			float3 uWorld = lerp(pelagic, overSky, snellWin * 0.86);
			uWorld += float3(0.52, 0.90, 1.0) * snellRim * 0.26;
			c = lerp(c, uWorld, saturate(Flood.z * 0.96 + 0.04));
		}
	}
}

GOut SkyPS(QOut i, float ths)
{
	float3 top = Tint.rgb, bot = Extra.rgb;
	float y = i.uv.y;
	float3 c = lerp(top, bot, smoothstep(0, 1, y));
	float t = Eye.w;
	if (Params.y > 0.5) {
		// カットイン: 集中線
		float2 q = (i.uv - 0.5) * float2(Screen.x * Screen.w, 1);
		float ang = atan2(q.y, q.x);
		float r = length(q);
		float ln = step(0.86, frac(sin(floor(ang * 40.) * 91.7) * 437.5 + t * 3.)) * smoothstep(0.15, 0.6, r);
		c = lerp(c, OutlineColor.rgb, ln * 0.55);
	} else if (ths >= 0) {
		float2 suv = float2(Params.z, Params.w);
		float2 q = i.uv - suv;
		q.x *= Screen.x * Screen.w;
		float sd = length(q);
		float vis = saturate(Extra.w);
		float hrS = Wx.y;
		float3 sunCol = SunTint();
		if (hrS > 5.5 && hrS < 6.5) {
			// 日食: 黒い太陽と燃えるコロナ環
			float coreE = smoothstep(0.048, 0.036, sd);
			float corona = exp(-abs(sd - 0.052) * 32.0) * (0.75 + 0.25 * sin(atan2(q.y, q.x) * 9.0 + t * 0.8));
			c = lerp(c, float3(0.02, 0.01, 0.03), coreE * vis);
			c += float3(1.0, 0.48, 0.22) * corona * 1.55 * vis;
			c += float3(1.0, 0.36, 0.18) * exp(-sd * 5.2) * 0.55 * vis;
		} else if (hrS > 3.5 && (hrS < 5.5 || hrS > 7.5)) {
			// 月夜・星夜: 柔らかな月輪と月の海模様
			float moonDisc = smoothstep(0.046, 0.036, sd);
			float crater = fbmSky(q * 36.0 + 2.3);
			c += float3(0.76, 0.84, 1.0) * exp(-sd * 6.5) * 0.45 * vis;
			c = lerp(c, float3(0.92, 0.95, 1.0) * lerp(0.82, 1.06, crater), moonDisc * vis);
		} else {
			c += sunCol * exp(-sd * 6.8) * 0.68 * vis;
			c += sunCol * smoothstep(0.052, 0.0, sd) * 1.45 * vis;
			c += sunCol * exp(-abs(y - 0.60) * 8.5) * (hrS > 0.5 && hrS < 3.5 ? 0.30 : 0.18) * vis;
		}
		float clAmt = 0.28;
		if (ths > 2.5 && ths < 3.5) clAmt = 0.08;
		else if (ths > 4.5 && ths < 5.5) clAmt = 0;
		else if (ths > 7.5 && ths < 8.5) clAmt = 0;
		else if (ths > 9.5 && ths < 13.0) clAmt = 0;
		else if (ths > 13.5 && ths < 14.5) clAmt = 0.05;
		else if (ths > 14.5 && ths < 15.5) clAmt = 0.66;
		else if (ths > 15.5) clAmt = 0.34;
		if (clAmt > 0.0) {
			float2 wDrift = (AirMain() + AirBreeze()) * 0.018;
			float2 cUv1 = float2(i.uv.x * 2.1, y * 1.5) - wDrift * t + float2(t * 0.008, t * 0.02);
			float2 cUv2 = float2(i.uv.x * 4.2, y * 3.0) - wDrift * (t * 1.6) + float2(-t * 0.012, 1.7);
			float cl1 = fbmSky(cUv1);
			float cl2 = fbmSky(cUv2);
			float cl = smoothstep(0.28, 0.78, cl1 * 0.65 + cl2 * 0.45);
			cl *= smoothstep(0.95, 0.26, y) * smoothstep(0.04, 0.22, y);
			float silver = pow(saturate(1.0 - cl2), 1.8) * exp(-sd * 3.6) * vis;
			float3 clBase = lerp(float3(0.76, 0.80, 0.88), float3(0.98, 0.99, 1.0), saturate(cl1 * 1.2)) * lerp(float3(1, 1, 1), sunCol, 0.45);
			float3 clCol = clBase + sunCol * silver * 0.85;
			if (FxNow.z > 0.01) clCol = lerp(clCol, float3(0.84, 0.92, 1.0), FxNow.z * 0.88);
			c = lerp(c, clCol, cl * clAmt);
		}
		if (FxNow.z > 0.01) c += float3(0.45, 0.62, 0.92) * FxNow.z * smoothstep(0.85, 0.05, y) * 0.55;
		if (ths < 2.5 || (ths > 5.5 && ths < 7.5) || (ths > 8.5 && ths < 9.5) || (ths > 12.5 && ths < 13.5) || (ths > 14.5 && ths < 15.5)) {
			float night = 1. - saturate(dot(Tint.rgb, float3(0.25, 0.5, 0.25)) * 3.0);
			if (night > 0.001) {
				float2 cell = floor(i.uv * float2(240, 135));
				float hs = hash21(cell);
				float star = step(0.992, hs) * smoothstep(0.78, 0.12, y) * night;
				c += (0.55 + 0.45 * sin(t * 1.8 + hs * 30.)) * star;
			}
		}
		float horz = smoothstep(0.18, 0.52, y) * smoothstep(0.92, 0.58, y);
		float skyA = smoothstep(0.88, 0.05, y);
		float gustS = GustAmt();
		[branch] if (ths < 0.5) {
			float streak = pow(0.5 + 0.5 * sin(i.uv.x * 4.2 - t * (0.18 + gustS * 0.25) + y * 1.4), 4);
			c += float3(1.0, 0.96, 0.78) * streak * skyA * 0.11;
			c = lerp(c, float3(0.8, 0.9, 1.0), horz * 0.06);
		} else if (ths < 1.5) {
			c = lerp(c, float3(1.0, 0.72, 0.42), horz * 0.14);
			c += float3(1, 0.55, 0.2) * exp(-abs(y - 0.58) * 10.0) * 0.12;
		} else if (ths < 2.5) {
			float ray = pow(0.5 + 0.5 * sin(i.uv.x * 9.0 + t * 0.2), 12);
			c += float3(0.75, 1, 0.5) * ray * skyA * 0.1;
			c = lerp(c, float3(0.55, 0.78, 0.62), horz * 0.08);
		} else if (ths < 3.5) {
			c = lerp(c, float3(0.78, 0.88, 1.0), horz * 0.14);
			float2 ap = float2(i.uv.x * 2.6 + t * 0.035, y * 1.7);
			float a1 = fbmSky(ap);
			float a2 = fbmSky(ap * 1.65 + float2(3.1, t * 0.025));
			float curtain = saturate(a1 * 0.55 + a2 * 0.45);
			curtain *= saturate(1.0 - abs(y - 0.22) * 2.6) * skyA;
			c += lerp(float3(0.14, 0.72, 0.52), float3(0.32, 0.4, 1.0), a2) * pow(curtain, 1.55) * 0.22;
			c += float3(0.7, 0.84, 1) * pow(skyA, 2) * 0.035;
		} else if (ths < 4.5) {
			c = lerp(c, float3(1.0, 0.82, 0.45), horz * 0.16);
			c += float3(1, 0.7, 0.3) * exp(-abs(y - 0.6) * 8.0) * 0.1;
		} else if (ths < 5.5) {
			c = lerp(c, float3(0.4, 0.1, 0.04), horz * 0.3);
			float heat = fbmSky(float2(i.uv.x * 1.5, y * 3.2 - t * 0.07));
			c += float3(1.0, 0.26, 0.04) * heat * heat * skyA * 0.14;
			c += float3(1, 0.42, 0.08) * exp(-abs(y - 0.54) * 6.5) * 0.1;
		} else if (ths < 6.5) {
			c = lerp(c, float3(0.42, 0.55, 0.32), horz * 0.16);
			float wisp = pow(saturate(sin(i.uv.x * 6.0 + t * 0.2) * sin(y * 9.0 - t * 0.15)), 8.0);
			c += float3(0.45, 0.9, 0.35) * wisp * skyA * 0.16;
		} else if (ths < 7.5) {
			c = lerp(c, float3(0.45, 0.38, 0.7), horz * 0.12);
			c += float3(0.4, 0.6, 1) * skyA * 0.05;
		} else if (ths < 8.5) {
			c = lerp(c, float3(0.02, 0.16, 0.3), 0.38);
			float2 cp = float2(i.uv.x * 3.4 + t * 0.06, y * 4.0 - t * 0.04);
			float ca = saturate(fbmSky(cp) * fbmSky(cp.yx * 1.25 + 2.0));
			c += float3(0.12, 0.5, 0.82) * ca * skyA * 0.16;
			float colx = i.uv.x * 5.5 + fbmSky(float2(i.uv.x * 2.0, t * 0.04)) * 0.7;
			float ray = pow(saturate(sin(colx * 6.28318) * 0.5 + 0.32), 14.0);
			c += float3(0.18, 0.62, 1.0) * ray * (0.12 + y * 0.32) * 0.09;
		} else if (ths < 9.5) {
			c = lerp(c, float3(0.82, 0.9, 0.98), horz * 0.14);
			c += float3(0.9, 0.96, 1) * skyA * 0.04;
		} else if (ths < 10.5) {
			c = lerp(c, float3(0.05, 0.06, 0.14), 0.32);
			float2 np = float2(i.uv.x * 1.7 + t * 0.018, y * 1.35);
			float n1 = fbmSky(np);
			float n2 = fbmSky(np * 2.05 + float2(4.0, -t * 0.012));
			float neb = saturate(n1 * 0.58 + n2 * 0.48);
			c += lerp(float3(0.36, 0.1, 0.68), float3(0.08, 0.36, 0.88), n2) * neb * neb * skyA * 0.4;
			float2 sg = i.uv * float2(380, 220);
			float2 scell = floor(sg);
			float2 sf = frac(sg) - 0.5;
			float sh = hash21(scell);
			float star = step(0.994, sh) * saturate(1.0 - length(sf) * 5.8);
			c += star * skyA * (0.5 + 0.5 * sin(t * 1.3 + sh * 18.0));
		} else if (ths < 11.5) {
			c = lerp(c, float3(0.07, 0.09, 0.13), 0.26);
			float2 bp = (i.uv - float2(0.5, 0.28)) * float2(Screen.x * Screen.w, 1);
			float ring = pow(0.5 + 0.5 * sin(length(bp) * 26.0 - t * 0.32), 16.0);
			c += float3(0.22, 0.68, 0.9) * ring * skyA * 0.07;
			float hx = abs(frac(i.uv.x * 7.0) - 0.5);
			c += float3(0.45, 0.6, 0.75) * smoothstep(0.47, 0.5, hx) * skyA * 0.035;
			float2 lg = i.uv * float2(110, 62);
			float2 lf = frac(lg) - 0.5;
			float lh = hash21(floor(lg) + floor(t * 1.4));
			c += float3(0.28, 0.88, 1.0) * step(0.991, lh) * saturate(1.0 - length(lf) * 6.2) * skyA * 0.32;
		} else if (ths < 12.5) {
			c = lerp(c, float3(0.26, 0.12, 0.4), horz * 0.28);
			float2 md = (float2(i.uv.x, y) - float2(0.72, 0.18)) * float2(1.8, 2.4);
			float moon = exp(-dot(md, md) * 7.0);
			c += float3(0.9, 0.84, 1.0) * moon * 0.72;
			c += float3(0.52, 0.32, 0.82) * exp(-dot(md, md) * 1.5) * skyA * 0.16;
			float beam = pow(saturate(1.0 - abs(i.uv.x - 0.72) * 16.0), 3.2) * saturate(0.48 - y);
			c += float3(0.7, 0.52, 1.0) * beam * 0.09;
		} else if (ths < 13.5) {
			c = lerp(c, float3(0.35, 0.32, 0.55), horz * 0.12);
			float2 lg = i.uv * float2(5.0, 3.0);
			float2 lc = floor(lg);
			float2 lf = frac(lg) - 0.5;
			float lh = hash21(lc);
			float orb = exp(-dot(lf, lf) * 10.0) * step(0.62, lh);
			c += float3(1.0, 0.72, 0.38) * orb * skyA * 0.45;
		} else if (ths < 14.5) {
			c = lerp(c, float3(0.55, 0.7, 0.86), 0.28);
			float2 g = abs(frac(i.uv * float2(7.0, 4.0)) - 0.5);
			float lattice = smoothstep(0.47, 0.5, max(g.x, g.y));
			float cau = pow(saturate(sin(i.uv.x * 14.0 + t * 0.35) * sin(i.uv.y * 9.0 - t * 0.28)), 8.0);
			c += float3(0.75, 0.9, 1.0) * (lattice * 0.35 + cau * 0.22) * skyA;
		} else if (ths < 15.5) {
			c = lerp(float3(1.0, 0.7, 0.36), float3(1.0, 0.94, 0.78), smoothstep(0.02, 0.7, y));
			float ray = pow(saturate(0.5 + 0.5 * sin(i.uv.x * 5.5 + t * 0.05)), 12.0);
			c += float3(1.0, 0.9, 0.55) * ray * skyA * 0.28;
			float2 hg = (i.uv - float2(0.5, 0.18)) * float2(1.15, 1.4);
			c += float3(1.0, 0.86, 0.5) * exp(-dot(hg, hg) * 2.2) * 0.55;
			float shell = exp(-abs(length(frac(i.uv * float2(2.2, 1.4)) - 0.5) - 0.28) * 14.0);
			c += float3(1.0, 0.95, 0.8) * shell * skyA * 0.2;
		} else {
			c = lerp(float3(0.98, 0.72, 0.48), float3(0.55, 0.5, 0.78), smoothstep(0.0, 0.8, y));
			float paint = fbmSky(float2(i.uv.x * 1.6, y * 1.2 + t * 0.01));
			c = lerp(c, float3(0.96, 0.88, 0.7), paint * skyA * 0.35);
			float2 lg = i.uv * float2(6.0, 3.5);
			float2 lf = frac(lg) - 0.5;
			float lamp = exp(-dot(lf, lf) * 18.0) * step(0.78, hash21(floor(lg)));
			c += float3(1.0, 0.75, 0.38) * lamp * skyA * 0.7;
		}
		AbyssAndSky(c, WorldRay(i.uv), ths, t, gustS);
	}
	return EmitZ(float4(c, 1), 1);
}
GOut PSSKY(QOut i) { return SkyPS(i, FogColor.a); }
GOut PSSKY0(QOut i) { return SkyPS(i, 0); }
GOut PSSKY1(QOut i) { return SkyPS(i, 1); }
GOut PSSKY2(QOut i) { return SkyPS(i, 2); }
GOut PSSKY3(QOut i) { return SkyPS(i, 3); }
GOut PSSKY4(QOut i) { return SkyPS(i, 4); }
GOut PSSKY5(QOut i) { return SkyPS(i, 5); }
GOut PSSKY6(QOut i) { return SkyPS(i, 6); }
GOut PSSKY7(QOut i) { return SkyPS(i, 7); }
GOut PSSKY8(QOut i) { return SkyPS(i, 8); }
GOut PSSKY9(QOut i) { return SkyPS(i, 9); }
GOut PSSKY10(QOut i) { return SkyPS(i, 10); }
GOut PSSKY11(QOut i) { return SkyPS(i, 11); }
GOut PSSKY12(QOut i) { return SkyPS(i, 12); }
GOut PSSKY13(QOut i) { return SkyPS(i, 13); }
GOut PSSKY14(QOut i) { return SkyPS(i, 14); }
GOut PSSKY15(QOut i) { return SkyPS(i, 15); }
GOut PSSKY16(QOut i) { return SkyPS(i, 16); }

float3 WeatherSample(float2 uv, float2 ofs, float3 col)
{
	return Tex.Sample(SL, saturate(uv + ofs)).rgb;
}

float Mote(float2 uv, float t, float2 vel, float density, float cutoff, float rad)
{
	float2 g = uv * density + t * vel;
	float2 cell = floor(g);
	float2 f = frac(g) - 0.5;
	float2 j = hash22(cell) - 0.5;
	return smoothstep(rad, 0, length(f - j * 0.55)) * step(cutoff, hash21(cell));
}

// 画面全体の空気。画質の段では分岐しない。風向きに塵が流れ、遠い空だけが薄く揺れる。
void AirCraft(inout float3 col, float2 uv, float z, float th, float t)
{
	bool pvMode = (Q.w < -0.5);
	if (pvMode && z < 0.26) return;
	float2 wind = AirMain() + AirBreeze();
	float gust = GustAmt();
	float sky = saturate((0.58 - uv.y) * 2.4);
	float far = (z > 0.04) ? smoothstep(0.28, 0.82, z) : (pvMode ? 0.0 : sky);
	float nearCut = (z > 0.02 && z < 0.2) ? 0.08 : 1.0;
	float veil = (pvMode ? (far * 0.36) : max(sky * 0.7, far)) * nearCut;
	if (veil < 0.02) return;
	float2 vel = wind * float2(0.045, -0.02) + float2(0.012, -0.008);
	float m1 = Mote(uv, t, vel, 38.0, 0.94, 0.07);
	float m2 = Mote(uv, t * 1.35, vel * 1.7 + float2(0.01, -0.015), 64.0, 0.97, 0.045);
	float3 tint = float3(1.0, 0.97, 0.86);
	if (th < 0.5) tint = float3(0.96, 0.98, 0.72);
	else if (th < 1.5) tint = float3(1.0, 0.72, 0.42);
	else if (th < 2.5) tint = float3(0.72, 1.0, 0.55);
	else if (th < 3.5) tint = float3(0.86, 0.94, 1.0);
	else if (th < 4.5) tint = float3(1.0, 0.86, 0.55);
	else if (th < 5.5) tint = float3(1.0, 0.42, 0.12);
	else if (th < 6.5) tint = float3(0.62, 0.95, 0.4);
	else if (th < 7.5) tint = float3(0.75, 0.82, 1.0);
	else if (th < 8.5) tint = float3(0.45, 0.82, 1.0);
	else if (th < 9.5) tint = float3(0.9, 0.96, 1.0);
	else if (th < 10.5) tint = float3(0.62, 0.55, 1.0);
	else if (th < 11.5) tint = float3(0.45, 0.85, 1.0);
	else if (th < 12.5) tint = float3(0.9, 0.72, 1.0);
	else if (th < 13.5) tint = float3(1.0, 0.82, 0.48);
	else if (th < 14.5) tint = float3(0.82, 0.9, 1.0);
	else if (th < 15.5) tint = float3(1.0, 0.94, 0.7);
	else tint = float3(1.0, 0.72, 0.84);
	float blow = 0.65 + saturate(max(AirL.z, 0.0) / 14.0) * 0.9;
	col += tint * (m1 * 0.5 + m2 * 0.9) * veil * (0.28 + gust * 0.45) * blow;
	float2 dir = wind;
	float dl = length(dir);
	dir = dl > 1e-4 ? dir / dl : float2(1.0, 0.15);
	float streak = pow(0.5 + 0.5 * sin(dot(uv, dir * float2(16.0, 6.0)) - t * (0.55 + gust * 0.9)), 6.0);
	col += tint * streak * veil * (0.025 + gust * 0.03);
	float horz = smoothstep(0.34, 0.48, uv.y) * (1.0 - smoothstep(0.52, 0.66, uv.y));
	float shim = vnoise(uv * float2(48.0, 18.0) + wind * t * 0.8);
	col += tint * horz * shim * 0.04 * (0.5 + gust * 0.5);
}

void HourFx(inout float3 col, float2 uv, float hour, float t)
{
	if (hour < 0.5) return;
	float horz = exp(-abs(uv.y - 0.44) * 5.2);
	float skyUp = saturate(0.55 - uv.y);
	if (hour < 1.5) {
		col = lerp(col, col * float3(1.08, 0.90, 0.74), 0.18);
		col += float3(1.0, 0.62, 0.34) * horz * 0.075;
	} else if (hour < 2.5) {
		col = lerp(col, col * float3(1.04, 0.98, 0.90), 0.09);
		col += float3(1.0, 0.92, 0.74) * horz * 0.035;
	} else if (hour < 3.5) {
		col = lerp(col, col * float3(1.10, 0.78, 0.56), 0.20);
		col += float3(1.0, 0.44, 0.16) * horz * 0.10;
	} else if (hour < 4.5) {
		col = lerp(col, col * float3(0.90, 0.94, 1.06), 0.12);
		col += float3(0.16, 0.26, 0.52) * skyUp * 0.05;
	} else if (hour < 5.5) {
		col = lerp(col, col * float3(0.86, 0.91, 1.05), 0.15);
	} else if (hour < 6.5) {
		col = lerp(col, col * float3(0.94, 0.84, 0.90), 0.14);
		col += float3(0.85, 0.26, 0.16) * horz * 0.06;
	} else if (hour < 7.5) {
		col = lerp(col, col * float3(0.88, 0.88, 1.10), 0.18);
		col += float3(0.45, 0.30, 0.72) * horz * 0.055;
	} else if (hour < 8.5) {
		col = lerp(col, col * float3(0.82, 0.88, 1.08), 0.16);
		float2 sg = uv * float2(280, 160);
		float2 sf = frac(sg) - 0.5;
		float sh = hash21(floor(sg));
		float tw = 0.55 + 0.45 * sin(t * 2.8 + sh * 40.0);
		float star = step(0.995, sh) * saturate(1.0 - length(sf) * 5.2) * tw;
		col += star * lerp(float3(0.82, 0.90, 1.0), float3(1.0, 0.92, 0.76), frac(sh * 13.7)) * saturate(0.42 - uv.y) * 0.9;
	} else {
		col = lerp(col, col * float3(0.84, 0.90, 1.08), 0.18);
		col += float3(0.32, 0.44, 0.72) * skyUp * 0.055;
	}
}

void WeatherFx(inout float3 col, float2 uv, float wx, float t)
{
	// 粒そのものはワールド側。ここは色味・レンズ水滴・霜縁・陽炎・稲妻。
	float cold = ColdAmt();
	if (cold > 0.35) {
		float edge = smoothstep(0.42, 0.92, length((uv - 0.5) * float2(1.35, 1.0)));
		float frostN = fbmSky(uv * float2(18.0, 10.0) + 1.3);
		float rimF = edge * smoothstep(0.38, 0.76, frostN) * cold;
		col = lerp(col, col * float3(0.88, 0.95, 1.04) + float3(0.10, 0.15, 0.22), rimF * 0.32);
	}
	if (wx < 0.5) return;
	float wet = (wx > 0.5 && wx < 1.5) ? 1.0 : ((wx > 4.5 && wx < 5.5) ? 1.25 : 0.0);
	if (wet > 0.0) {
		col = lerp(col, col * float3(0.88, 0.93, 1.0), 0.09);
		float2 grid = float2(14, 8);
		float2 uvD = uv + float2(0.0, -t * 0.055 * wet);
		float2 cell = floor(uvD * grid);
		float2 f = frac(uvD * grid);
		float h = hash21(cell + 3.1);
		float slide = frac(t * (0.14 + h * 0.16) + h * 5.0);
		float2 ctr = float2(0.5 + (hash21(cell + 1.7) - 0.5) * 0.46, lerp(0.18, 0.84, slide * slide));
		float d = length((f - ctr) * float2(1.0, 0.82));
		float drop = smoothstep(0.15, 0.035, d) * step(0.74, h);
		float2 nrm = (f - ctr) / max(d, 1e-3);
		float3 bent = WeatherSample(uv, nrm * drop * 0.014, col);
		col = lerp(col, bent, drop * 0.52);
		float specD = smoothstep(0.08, 0.01, length(f - ctr + float2(0.035, 0.04))) * drop;
		col += float3(0.85, 0.94, 1.0) * specD * 0.35;
		if (wx > 4.5 && frac(t * 0.17) > 0.97) col += float3(0.45, 0.52, 0.68) * 0.38;
	} else if (wx < 2.5) {
		col = lerp(col, col * float3(0.93, 0.96, 1.02), 0.07);
	} else if (wx < 3.5) {
		float driftA = fbmSky(uv * float2(4.0, 2.5) - float2(t * 0.12, -t * 0.05));
		col = lerp(col, col * float3(0.88, 0.76, 0.64) + float3(0.04, 0.02, 0.015), 0.08 + driftA * 0.06);
	} else if (wx < 4.5) {
		float fog = smoothstep(0.48, 0.0, uv.y) * (0.28 + 0.12 * sin(uv.x * 7.0 + t * 0.22));
		col = lerp(col, float3(0.78, 0.83, 0.88), saturate(fog) * 0.16);
	} else if (wx < 6.5) {
		float driftS = fbmSky(uv * float2(5.5, 2.2) - float2(t * 0.32, t * 0.04));
		col = lerp(col, col * float3(1.00, 0.88, 0.68) + float3(0.05, 0.035, 0.015), 0.07 + driftS * 0.08);
	} else if (wx < 7.5) {
		col = lerp(col, col * float3(0.92, 0.96, 1.02), 0.07);
	} else if (wx > 8.5) {
		col = lerp(col, col * float3(1.04, 0.97, 0.88), 0.07);
	}
}

// 近い画素（キャラと足元）はずらさない。陽炎や塵は空と遠い地面だけ。
float3 FarBend(float3 col, float2 uv, float t, float mask, float amp)
{
	if (mask < 0.02 || amp < 0.00005) return col;
	float yb = uv.y * 96.0 + uv.x * 8.0;
	float w1 = sin(yb + t * 2.8);
	float w2 = sin(yb * 0.43 - t * 1.35 + uv.x * 14.0);
	float2 ofs = float2(w1 * 0.8 + w2 * 0.45, w2 * 0.2) * amp * mask;
	float3 bent = Tex.SampleLevel(SL, saturate(uv + ofs), 0).rgb;
	float3 base = Tex.SampleLevel(SL, uv, 0).rgb;
	col += (bent - base) * saturate(mask);
	return col;
}

// マップごとに一つの空間技法。すべて世界座標の視線と平面に乗せる。近い画素（キャラ・移動マス）には掛けない。
void StageSignature(inout float3 col, float2 uv, float th, float t, float z, float sky, float far, float presence, float zMax)
{
	if (th < 0) return;
	float clear = smoothstep(0.16, 0.44, z);
	float pres = saturate(presence);
	if (max(sky * clear, far) * pres < 0.02) return;
	float room = 0.62;
	if (z > 0.02) {
		float front = saturate((zMax - z) * 14.0);
		float nearC = 1.0 - smoothstep(0.05, 0.22, z);
		room = saturate(1.0 - max(front, nearC * 0.94));
	}
	float veil = max(sky * clear, far * room) * pres;
	if (veil < 0.02) return;
	float gust = GustAmt();
	float3 rd = WorldRay(uv);
	float yaw = atan2(rd.x, rd.z);
	float3 wpos = Eye.xyz + rd * (max(z, 0.45) * max(Fog.y, 60.0));
	float2 wxz = wpos.xz;
	[branch] if (th < 0.5) {
		float2 p = wxz * float2(0.18, 0.07) - float2(t * (0.9 + gust * 0.8), t * 0.2);
		float rib = smoothstep(0.42, 0.78, fbmSky(p) * 0.65 + vnoise(p * 2.3 + 1.9) * 0.5);
		float2 sg = wxz * 0.85 - float2(t * 1.4, t * 0.35);
		float2 sc = floor(sg);
		float seed = smoothstep(0.12, 0.02, length(frac(sg) - 0.5 - (hash22(sc) - 0.5) * 0.4)) * step(0.78, hash21(sc));
		col += float3(0.95, 0.98, 0.72) * (rib * 0.38 + seed * 0.55) * veil;
	} else if (th < 1.5) {
		float2 dp = wxz * float2(0.14, 0.28) - float2(t * 0.75, t * 0.18);
		float colm = smoothstep(0.4, 0.78, fbmSky(dp) * 0.65 + vnoise(dp * 2.4) * 0.5);
		col += float3(1.0, 0.48, 0.16) * colm * veil * 0.44;
	} else if (th < 2.5) {
		float ray = pow(0.5 + 0.5 * sin(yaw * 16.0 + fbmSky(wxz * 0.08 + t * 0.05) * 2.5 - t * 0.2), 8.0);
		float2 fg = wxz * 0.65 + float2(sin(t * 0.5), cos(t * 0.4)) * 0.5;
		float2 fc = floor(fg);
		float spore = smoothstep(0.14, 0.02, length(frac(fg) - 0.5 - (hash22(fc) - 0.5) * 0.4)) * step(0.75, hash21(fc));
		col += float3(0.72, 1.0, 0.48) * (ray * 0.42 + spore * 0.55) * veil;
	} else if (th < 3.5) {
		float2 ap = float2(yaw * 2.6 + t * 0.05, rd.y * 3.2);
		float a = fbmSky(ap);
		float b = vnoise(ap * 1.9 + 4.0);
		float curtain = pow(saturate(a * 0.6 + b * 0.5), 1.5);
		float2 dg = wxz * 1.1 - float2(t * 1.6, t * 0.4);
		float diamond = step(0.94, hash21(floor(dg))) * (0.5 + 0.5 * sin(t * 6.0 + hash21(floor(dg)) * 30.0));
		col += lerp(float3(0.15, 0.88, 0.58), float3(0.38, 0.45, 1.0), b) * curtain * veil * 0.52;
		col += float3(0.88, 0.96, 1.0) * diamond * veil * 0.45;
	} else if (th < 4.5) {
		float2 sp = wxz * float2(0.16, 0.45) - float2(t * 1.3, t * 0.25);
		float veilS = smoothstep(0.38, 0.76, fbmSky(sp) * 0.65 + vnoise(sp * 2.3) * 0.5);
		col += float3(1.0, 0.78, 0.35) * veilS * veil * 0.42;
	} else if (th < 5.5) {
		float2 eg = float2(yaw * 18.0 + sin(t * 0.6 + wpos.y * 0.2), wpos.y * 0.45 - t * 1.1);
		float2 ec = floor(eg);
		float2 ef = frac(eg) - 0.5 - (hash22(ec) - 0.5) * 0.4;
		float ember = smoothstep(0.14, 0.02, length(ef)) * step(0.7, hash21(ec));
		float plume = smoothstep(0.4, 0.78, fbmSky(wxz * 0.12 - float2(t * 0.2, t * 0.35)));
		col += float3(1.0, 0.32, 0.04) * (ember * 0.85 + plume * 0.32) * veil;
	} else if (th < 6.5) {
		float2 mp = wxz * 0.14;
		float sheet = smoothstep(0.34, 0.74, fbmSky(mp + float2(t * 0.14, -t * 0.09)));
		float2 wg = wxz * 0.45;
		float2 wc = floor(wg);
		float wisp = exp(-length(frac(wg) - 0.5 - (hash22(wc) - 0.5) * 0.35) * 10.0) * step(0.74, hash21(wc));
		col = lerp(col, float3(0.26, 0.48, 0.2), saturate(sheet * far * room) * 0.52);
		col += float3(0.45, 1.0, 0.35) * wisp * veil * 0.55;
	} else if (th < 7.5) {
		float2 p = PlaneXZ(rd, 18.0, 0.12) - float2(32.0, 32.0);
		float r = length(p) * 0.045;
		float ring = exp(-abs(frac(r * 2.5 - t * 0.06) - 0.5) * 24.0);
		float spin = 0.5 + 0.5 * sin(atan2(p.y, p.x) * 8.0 - t * 0.45);
		col += float3(0.45, 0.75, 1.0) * ring * spin * veil * 0.58;
	} else if (th < 8.5) {
		float c1 = CausAt(wxz * 0.24 + float2(t * 0.12, -t * 0.08), t);
		float shaft = pow(0.5 + 0.5 * sin(yaw * 12.0 + t * 0.2), 10.0);
		col += float3(0.18, 0.72, 1.0) * (c1 * 0.45 + shaft * 0.35) * veil;
	} else if (th < 9.5) {
		float ang = atan2(rd.y + 0.08, sin(yaw - 0.6));
		float rad = length(float2(sin(yaw - 0.6), rd.y + 0.08));
		float arc = exp(-pow((rad - 0.42) * 9.0, 2.0));
		float3 bow = lerp(float3(1, 0.35, 0.35), lerp(float3(0.4, 1, 0.45), float3(0.35, 0.55, 1), saturate(ang)), saturate(ang));
		float spray = smoothstep(0.38, 0.76, fbmSky(wxz * 0.18 - float2(0, t * 0.8)));
		col += (bow * arc * 0.55 + float3(0.82, 0.94, 1.0) * spray * 0.32) * veil;
	} else if (th < 10.5) {
		float2 u = float2(yaw * 2.0, rd.y * 2.6);
		float n = fbmSky(u + t * 0.02) * 0.6 + vnoise(u * 2.2 - t * 0.015) * 0.5;
		float2 sg = float2(yaw * 120.0, rd.y * 180.0);
		float star = step(0.99, hash21(floor(sg))) * saturate(1.0 - length(frac(sg) - 0.5) * 5.5);
		col += lerp(float3(0.48, 0.12, 0.82), float3(0.1, 0.45, 1.0), saturate(n)) * n * veil * 0.58;
		col += float3(0.92, 0.96, 1.0) * star * veil * 0.85;
	} else if (th < 11.5) {
		float2 g = abs(frac(wxz * 0.35) - 0.5);
		float grid = smoothstep(0.45, 0.495, max(g.x, g.y));
		float scan = pow(0.5 + 0.5 * sin(wpos.y * 2.5 - t * 2.4), 10.0);
		float2 bc = floor(wxz * 0.35);
		float blink = step(0.8, hash21(bc)) * (0.4 + 0.6 * sin(t * 3.2 + hash21(bc) * 14.0));
		col += float3(0.25, 0.88, 1.0) * (grid * 0.45 + scan * 0.28 + blink * grid * 0.55) * veil;
	} else if (th < 12.5) {
		float3 moonDir = normalize(float3(0.45, 0.38, 0.8));
		float md = saturate(dot(rd, moonDir));
		float moon = pow(md, 180.0) + pow(md, 16.0) * 0.35;
		float ray = pow(0.5 + 0.5 * sin(yaw * 14.0 + t * 0.15), 10.0);
		col += (float3(0.92, 0.86, 1.0) * moon * 0.75 + float3(0.68, 0.48, 1.0) * ray * 0.35) * veil;
	} else if (th < 13.5) {
		float2 lg = wxz * 0.28 + float2(sin(t * 0.2), cos(t * 0.18)) * 0.35;
		float2 lc = floor(lg);
		float2 lf = frac(lg) - 0.5 - (hash22(lc) - 0.5) * 0.4;
		float lh = hash21(lc);
		float orb = exp(-dot(lf, lf) * 16.0) * step(0.56, lh);
		float bob = 0.55 + 0.45 * sin(t * 1.4 + lh * 12.0);
		col += float3(1.0, 0.74, 0.36) * orb * bob * veil * 0.82;
	} else if (th < 14.5) {
		float2 g = abs(frac(wxz * 0.5) - 0.5);
		float frame = smoothstep(0.42, 0.49, max(g.x, g.y));
		float streak = pow(0.5 + 0.5 * sin(yaw * 9.0 + t * 0.35), 8.0);
		col += float3(0.75, 0.88, 1.0) * (frame * 0.55 + streak * 0.28) * veil;
	} else if (th < 15.5) {
		float ray = pow(0.5 + 0.5 * sin(yaw * 6.0 + t * 0.12), 12.0);
		float halo = pow(saturate(rd.y), 6.0);
		col += (float3(1.0, 0.95, 0.72) * ray * 0.45 + float3(1.0, 0.98, 0.88) * halo * 0.35) * veil;
	} else {
		float2 pg = wxz * 0.4 + float2(sin(t * 0.25), cos(t * 0.2)) * 0.3;
		float2 pc = floor(pg);
		float2 pf = frac(pg) - 0.5 - (hash22(pc) - 0.5) * 0.35;
		float petal = exp(-dot(pf, pf) * 14.0) * step(0.48, hash21(pc));
		col += float3(1.0, 0.7, 0.84) * petal * veil * 0.7;
	}
}

void ThemeWorld(inout float3 col, float2 uv, float th, float t, float z)
{
	if (th < 0) return;
	bool pvMode = (Q.w < -0.5);
	if (pvMode && z < 0.24) return;
	float tier = StageTier();
	float presence = (tier < 0.5) ? 0.28 : (0.42 + tier * 0.12);
	float sky = saturate((0.4 - uv.y) * 2.5);
	float hasZ = step(0.02, z);
	float far = hasZ * smoothstep(0.5, 0.84, z);
	float zMax = z, zMin = z;
	bool needEdge = (!pvMode && tier > 2.5 && hasZ > 0.5);
	if (needEdge) {
		float2 px = Screen.zw * 1.8;
		float zr = DepthMap.SampleLevel(SL, uv + float2(px.x, 0), 0).r;
		float zl = DepthMap.SampleLevel(SL, uv - float2(px.x, 0), 0).r;
		zMax = max(zr, zl);
		zMin = min(zr, zl);
	}
	StageSignature(col, uv, th, t, z, pvMode ? (sky * 0.45) : sky, far, pvMode ? (presence * 0.42) : max(presence, 0.72), zMax);
	if (needEdge) {
		float front = saturate((zMax - z) * (tier > 5.5 ? 12.0 : 9.0));
		float back = saturate((z - zMin) * 6.0);
		float3 edge = float3(1, 0.97, 0.92);
		float rimK = (tier > 5.5) ? 0.16 : ((tier > 4.5) ? 0.12 : 0.08);
		col += edge * front * rimK;
		col *= 1.0 - back * (tier > 5.5 ? 0.14 : 0.1);
	}
}

// HUD の前。明るいところを抜き、ぼかして、太陽方向へ筋を足す。
float4 PSBloom(QOut i) : SV_Target
{
	float3 color = min(Tex.Sample(SL, i.uv).rgb, 4);
	float brightness = dot(color, float3(0.2126, 0.7152, 0.0722));
	float knee = 0.16;
	float thr = Params.y;
	float soft = saturate((brightness - thr + knee) / max(1e-3, knee * 2.));
	float contrib = max(soft * soft * knee, brightness - thr);
	contrib = max(contrib, 0) / max(brightness, 1e-4);
	return float4(color * contrib, 1);
}

float4 PSBlur(QOut i) : SV_Target
{
	float2 step = Params.xy * Params.z * max(Params.w, 1);
	float3 c = Tex.Sample(SL, i.uv).rgb * 0.227027;
	c += (Tex.Sample(SL, i.uv + step).rgb + Tex.Sample(SL, i.uv - step).rgb) * 0.1945946;
	c += (Tex.Sample(SL, i.uv + step * 2).rgb + Tex.Sample(SL, i.uv - step * 2).rgb) * 0.1216216;
	c += (Tex.Sample(SL, i.uv + step * 3).rgb + Tex.Sample(SL, i.uv - step * 3).rgb) * 0.054054;
	c += (Tex.Sample(SL, i.uv + step * 4).rgb + Tex.Sample(SL, i.uv - step * 4).rgb) * 0.016216;
	return float4(c, 1);
}

// カット／着弾の画面演出。full=1 はカット専用パス（筋・強い空気遠近）。
float3 CutCine(float3 col, float2 uv, float2 asp, float2 px, float zpix, float3 bloom, float gt, int full)
{
	float cut = saturate(FxMore.z);
	float crit = saturate(FxNow.x);
	float fairy = saturate(FxNow.y);
	float hit = saturate(CamFwd.w);
	float2 da = (uv - 0.5) * asp;
	float r = length(da);
	float waveR = (1.0 - hit) * 0.90;
	float ring = exp(-pow(r - waveR, 2.0) * 88.0) * hit;
	float punch = hit * hit * (0.50 + 0.50 * (1.0 - saturate(r)));
	col += float3(1.00, 0.82, 0.56) * ring * (0.55 + 0.35 * cut);
	col += col * punch * 0.26;
	col += bloom * punch * 0.40;
	[branch] if (hit > 0.02) {
		float2 ca = (uv - 0.5) * px * (20.0 * hit);
		float cr = Tex.SampleLevel(SL, uv + ca, 0).r;
		float cb = Tex.SampleLevel(SL, uv - ca, 0).b;
		col.r = lerp(col.r, cr, hit * 0.56);
		col.b = lerp(col.b, cb, hit * 0.56);
		// 着弾時の放射状スピードブラー（周囲の臨場感だけ伸ばし中央のキャラは鮮明に保つ）
		float radBlur = smoothstep(0.18, 0.72, r) * hit * (0.28 + 0.24 * cut);
		float3 rb = (Tex.SampleLevel(SL, uv - da * (0.012 * hit), 0).rgb + Tex.SampleLevel(SL, uv - da * (0.024 * hit), 0).rgb) * 0.5;
		col = lerp(col, rb, radBlur);
	}
	float cBoost = 0.55 + 0.90 * cut;
	float cRing = exp(-pow(r - 0.16 * (1.25 - crit), 2.0) * 36.0);
	col += float3(1.00, 0.92, 0.40) * crit * (0.22 + 0.50 * cRing) * cBoost;
	col += bloom * crit * 0.55 * cBoost;
	col = lerp(col, col * float3(1.16, 1.06, 0.82), crit * 0.38 * cBoost);
	float air = smoothstep(0.16, 0.90, zpix);
	float3 haze = FogColor.rgb * 1.10 + bloom * 0.32;
	col = lerp(col, lerp(col, haze, 0.70), air * (0.22 + 0.40 * cut));
	[branch] if (full != 0) {
		float streak = 0;
		[unroll] for (int k = -4; k <= 4; k++) {
			if (k == 0) continue;
			float3 s = Tex.SampleLevel(SL, uv + float2(px.x * 10.0 * k, 0), 0).rgb;
			streak += max(0, dot(s, float3(0.30, 0.59, 0.11)) - 0.62);
		}
		streak *= 0.11;
		col += float3(1.00, 0.94, 0.78) * streak * (0.16 + 0.42 * cut + 0.50 * crit);
		float vig = saturate(1.0 - pow(r * (1.04 + 0.22 * cut), 2.05));
		col *= lerp(0.52, 1.0, vig);
		float g = hash21(uv * Screen.xy + float2(gt * 37.1, gt * 19.7)) - 0.5;
		col += g * (0.016 + 0.024 * cut);
		float3 mapped = col * col * (3.0 - 2.0 * saturate(col));
		col = lerp(col, mapped, 0.14 + 0.12 * cut);
	}
	col += float3(0.55, 0.82, 1.00) * fairy * 0.10 * cut;
	return col;
}

float4 PSGrade(QOut i) : SV_Target
{
	float3 scene = Tex.Sample(SL, i.uv).rgb;
	float3 bloom = ShadowMap.Sample(SL, i.uv).rgb;
	float3 col = scene + bloom * Params.y;
	float2 suv = float2(Params.z, Params.w);
	float2 toSun = suv - i.uv;
	float2 asp = float2(Screen.x * Screen.w, 1);
	float dist = length(toSun * asp);
	float3 shaft = 0;
	float wsum = 0;
	int shaftN = 8;
	// 筋は太陽が空にあるとき、空の側だけ。盤面へ放射状に広げない。
	float sky = saturate((0.46 - i.uv.y) * 2.6);
	float sunUp = saturate((0.4 - suv.y) * 3.2);
	float shaftMask = Extra.w * saturate(0.7 - dist) * sky * sunUp;
	[branch] if (shaftMask > 1e-4) {
		[loop] for (int k = 1; k <= shaftN; k++) {
			float t = k / (float)shaftN;
			float w = 1. - t;
			shaft += ShadowMap.SampleLevel(SL, i.uv + toSun * t * 0.85, 0).rgb * w;
			wsum += w;
		}
	}
	float th = FogColor.a;
	float3 grade = float3(1, 1, 1);
	float shaftK = 1;
	if (th < 0) shaftK = 0;
	else if (th < 0.5) { grade = float3(1.02, 1.03, 0.97); shaftK = 0.85; }
	else if (th < 1.5) { grade = float3(1.04, 0.98, 0.92); shaftK = 0.45; }
	else if (th < 2.5) { grade = float3(0.97, 1.03, 0.97); shaftK = 0.7; }
	else if (th < 3.5) { grade = float3(0.98, 0.99, 1.03); shaftK = 0.1; }
	else if (th < 4.5) { grade = float3(1.04, 1.0, 0.92); shaftK = 0.75; }
	else if (th < 5.5) { grade = float3(1.03, 0.95, 0.9); shaftK = 0.08; }
	else if (th < 6.5) { grade = float3(0.97, 1.02, 0.95); shaftK = 0.3; }
	else if (th < 7.5) { grade = float3(0.97, 0.98, 1.03); shaftK = 0.55; }
	else if (th < 8.5) { grade = float3(0.92, 0.98, 1.03); shaftK = 0.12; }
	else if (th < 9.5) { grade = float3(0.98, 0.99, 1.02); shaftK = 0.9; }
	else if (th < 10.5) { grade = float3(0.96, 0.98, 1.14); shaftK = 0.08; }
	else if (th < 11.5) { grade = float3(0.9, 0.95, 1.04); shaftK = 0.08; }
	else if (th < 12.5) { grade = float3(1.08, 0.96, 1.14); shaftK = 0.1; }
	else if (th < 13.5) { grade = float3(0.96, 0.97, 1.06); shaftK = 0.55; }
	else if (th < 14.5) { grade = float3(0.94, 0.97, 1.06); shaftK = 0.15; }
	else if (th < 15.5) { grade = float3(1.06, 1.02, 0.92); shaftK = 0.85; }
	else { grade = float3(1.04, 0.98, 1.02); shaftK = 0.4; }
	float gt = Eye.w;
	float zpix = DepthMap.SampleLevel(SL, i.uv, 0).r;
	float shaftAmt = 0.22 + saturate(StageTier() / 6.0) * 0.28;
	float3 shaftAdd = shaft / max(wsum, 1e-3) * shaftMask * shaftAmt * shaftK;
	float2 px = Screen.zw;
	bool pvMode = (Q.w < -0.5);
	float vig = pvMode ? 0.30 : 1.0;
	if (pvMode) grade = lerp(float3(1, 1, 1), grade, 0.36);
	ThemeWorld(col, i.uv, th, gt, zpix);
	if (StageTier() > 1.5 && zpix > 0.32) {
		float airZ = smoothstep(0.32, 0.86, zpix);
		float3 scatter = FogColor.rgb;
		if (th < 0.5) scatter = float3(0.70, 0.86, 1.0);
		else if (th < 1.5) scatter = float3(1.0, 0.70, 0.40);
		else if (th < 2.5) scatter = float3(0.55, 0.86, 0.60);
		else if (th < 3.5) scatter = float3(0.78, 0.88, 1.0);
		else if (th < 4.5) scatter = float3(1.0, 0.80, 0.45);
		else if (th < 5.5) scatter = float3(1.0, 0.38, 0.14);
		else if (th < 6.5) scatter = float3(0.50, 0.76, 0.44);
		else if (th < 7.5) scatter = float3(0.54, 0.68, 0.96);
		else if (th < 8.5) scatter = float3(0.24, 0.72, 0.96);
		else if (th < 9.5) scatter = float3(0.80, 0.92, 1.0);
		else if (th < 10.5) scatter = float3(0.38, 0.28, 0.76);
		else if (th < 11.5) scatter = float3(0.24, 0.66, 0.88);
		else if (th < 12.5) scatter = float3(0.68, 0.44, 0.92);
		else if (th < 13.5) scatter = float3(0.92, 0.72, 0.44);
		else if (th < 14.5) scatter = float3(0.72, 0.88, 1.0);
		else if (th < 15.5) scatter = float3(1.0, 0.90, 0.62);
		else scatter = float3(0.96, 0.74, 0.88);
		col = lerp(col, col + scatter * SunTint() * 0.10, airZ * (pvMode ? 0.24 : 0.44));
	}
	// 高温・砂漠・火山・熱波では遠景の空気を陽炎で微細に揺らす（手前のキャラや盤面は揺らさない）
	{
		float heatShimmer = HotAmt();
		if (th > 4.5 && th < 5.5) heatShimmer = max(heatShimmer, 0.78);
		if (heatShimmer > 0.15) {
			float farMask = pvMode ? ((zpix > 0.32) ? smoothstep(0.36, 0.84, zpix) * 0.45 : 0.0)
				: ((zpix > 0.02) ? smoothstep(0.28, 0.74, zpix) : saturate((0.55 - i.uv.y) * 2.4));
			col = FarBend(col, i.uv, gt * 1.15, farMask * heatShimmer * 0.55, 0.0018 * heatShimmer);
		}
	}
	col += shaftAdd;
	float2 q = (i.uv - 0.5) * asp;
	col *= 1. - saturate(dot(q, q) * 1.15) * Extra.z * 0.28 * vig;
	float y = dot(col, float3(0.2126, 0.7152, 0.0722));
	col = lerp(y.xxx, col, 1.06);
	col *= grade;
	{
		float rainW = Wx.x;
		if (rainW > 4.5 && rainW < 5.5) {
			float sheet = 0.1 + 0.04 * sin(gt * 0.35 + i.uv.x * 5.0);
			col = lerp(col, col * float3(0.7, 0.76, 0.86) + float3(0.04, 0.06, 0.09), sheet);
		}
	}
	// 標準は輪郭を少し立てる。高画質は弱く、超綺麗は色ずれを足す。軽量はこの分岐に入らない。
	if (Q.x > 0.5 && Q.x < 3.5) {
		float k = (Q.x < 1.5) ? 0.16 : ((Q.x < 2.5) ? 0.08 : 0.04);
		float3 nb = (Tex.Sample(SL, i.uv + px).rgb + Tex.Sample(SL, i.uv - px).rgb
			+ Tex.Sample(SL, i.uv + float2(px.x, -px.y)).rgb + Tex.Sample(SL, i.uv + float2(-px.x, px.y)).rgb) * 0.25;
		col += (col - nb) * k;
	}
	if (Q.x > 2.5 && Q.x < 3.5) {
		float nearKeep = (zpix > 0.02) ? lerp(0.22, 1.0, smoothstep(0.28, 0.62, zpix)) : 0.35;
		float2 ca = (i.uv - 0.5) * px * 1.6;
		float3 fr = float3(Tex.Sample(SL, i.uv + ca).r, col.g, Tex.Sample(SL, i.uv - ca).b);
		col = lerp(col, fr, 0.1 * nearKeep);
	}
	AirCraft(col, i.uv, zpix, th, gt);
	WeatherFx(col, i.uv, Extra.x, gt);
	HourFx(col, i.uv, Extra.y, gt);
	{
		float crit = saturate(FxNow.x);
		float fairy = saturate(FxNow.y);
		float bolt = saturate(FxNow.z);
		if (crit > 0.005) {
			float2 d = i.uv - 0.5;
			float2 da = d * asp;
			float r = length(da);
			float ang = atan2(da.y, da.x);
			float rays = pow(saturate(sin(ang * 26.0 + gt * 12.0) * 0.5 + 0.5), 6.0) * smoothstep(0.18, 0.65, r);
			float rim = smoothstep(0.28, 0.78, r);
			float2 ca = d * px * (6.0 * crit);
			float3 split = float3(Tex.SampleLevel(SL, i.uv + ca, 0).r, col.g, Tex.SampleLevel(SL, i.uv - ca, 0).b);
			col = lerp(col, split, crit * 0.65);
			col += float3(1.0, 0.88, 0.42) * (rays * 0.35 + rim * 0.28) * crit;
			col += float3(1.0, 0.96, 0.85) * pow(crit, 2.2) * 0.25;
		}
		if (fairy > 0.005) {
			float2 d = i.uv - 0.5;
			float2 da = d * asp;
			float r = length(da);
			float ang = atan2(da.y, da.x);
			float halo = smoothstep(0.24, 0.82, r);
			float3 prism = lerp(float3(1.0, 0.56, 0.92), float3(0.52, 0.92, 1.0), 0.5 + 0.5 * sin(ang * 3.0 - gt * 3.8));
			prism = lerp(prism, float3(1.0, 0.92, 0.62), 0.35 * (0.5 + 0.5 * cos(ang * 5.0 + gt * 2.5)));
			float2 bg = i.uv * float2(18.0, 10.0) + float2(gt * 0.18, -gt * 0.24);
			float2 bc = floor(bg);
			float bh = hash21(bc);
			float orb = exp(-dot(frac(bg) - 0.5, frac(bg) - 0.5) * 14.0) * step(0.76, bh) * (0.55 + 0.45 * sin(gt * 7.0 + bh * 20.0));
			col += prism * (halo * 0.38 + orb * 0.55) * fairy;
			col = lerp(col, col * float3(1.06, 0.98, 1.08), fairy * 0.32);
		}
		if (bolt > 0.005) {
			col += float3(0.62, 0.78, 1.0) * bolt * 0.24;
		}
	}
	{
		int inCut = FxMore.z > 0.4;
		[branch] if (CamFwd.w > 0.012 || inCut)
			col = CutCine(col, i.uv, asp, px, zpix, bloom, gt, inCut);
	}
	{
		float3 x = max(col, 0.0) * 1.32;
		float3 aces = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
		col = lerp(saturate(col), saturate(aces), 0.62);
	}
	{
		float under = saturate(Flood.z);
		if (under > 0.02) {
			float edge = saturate(length((i.uv - 0.5) * asp) * 1.28);
			float centerKeep = lerp(0.35, 1.0, smoothstep(0.08, 0.45, edge));
			float2 wob = float2(sin(i.uv.y * 34.0 + gt * 1.55), cos(i.uv.x * 28.0 - gt * 1.20)) * (0.0022 * under * centerKeep);
			float3 bent = Tex.SampleLevel(SL, i.uv + wob, 0).rgb;
			col = lerp(col, bent, under * 0.30);
			float ray = pow(0.5 + 0.5 * sin((i.uv.x - i.uv.y * 0.28) * 16.0 - gt * 0.45), 6.0) * saturate(1.15 - i.uv.y * 1.1);
			float2 mg = i.uv * float2(26.0, 15.0) + float2(sin(gt * 0.35) * 0.4, gt * 0.28);
			float2 mc = floor(mg);
			float mh = hash21(mc);
			float mote = exp(-dot(frac(mg) - 0.5, frac(mg) - 0.5) * 20.0) * step(0.84, mh) * (0.5 + 0.5 * sin(gt * 3.2 + mh * 18.0));
			col = lerp(col, col * float3(0.56, 0.84, 1.02) + float3(0.02, 0.07, 0.12), under * 0.42);
			col += float3(0.38, 0.80, 0.98) * (ray * 0.11 + mote * 0.14) * under;
			col *= lerp(1.0, 0.84, edge * edge * under);
		} else if (Flood.y > 0.5 && zpix > 0.02 && zpix < 0.98) {
			// カメラが水上でも、水没フィールド全体の空気感として微かな水面の照り返しを遠景へ添える
			float seaGlow = smoothstep(0.32, 0.88, zpix) * 0.14;
			col += float3(0.16, 0.46, 0.68) * seaGlow;
		}
	}
	if (Field.x > 0.02) {
		float g = saturate(Field.x);
		float2 d = (i.uv - 0.5) * asp;
		float radG = length(d);
		float edgeG = smoothstep(0.18, 0.72, radG);
		float2 pullUv = i.uv - float2(0.0, 0.0028 * g * edgeG * (0.6 + 0.4 * sin(gt * 2.6 + i.uv.x * 12.0)));
		col = lerp(col, Tex.SampleLevel(SL, pullUv, 0).rgb, g * edgeG * 0.28);
		float streakG = pow(0.5 + 0.5 * sin(i.uv.x * 96.0), 10.0) * frac(i.uv.y * 4.0 - gt * 1.4) * edgeG;
		col *= lerp(1.0, 0.74, g * saturate(radG * 1.12));
		col = lerp(col, col * float3(0.76, 0.80, 0.92), g * 0.34);
		col += float3(0.46, 0.52, 0.88) * streakG * g * 0.12;
	}
	if (Field.y > 0.02) {
		float r = saturate(Field.y);
		float2 d = (i.uv - 0.5) * asp;
		float edgeR = smoothstep(0.16, 0.68, length(d));
		float2 wob = float2(sin(i.uv.y * 64.0 + gt * 2.4), cos(i.uv.x * 48.0 - gt * 1.9)) * (0.0018 * r * edgeR);
		float3 loose = float3(Tex.SampleLevel(SL, i.uv + wob, 0).r, col.g, Tex.SampleLevel(SL, i.uv - wob, 0).b);
		col = lerp(col, loose, r * 0.28);
		col = lerp(col, col * float3(1.06, 1.02, 0.92), r * 0.26);
	}
	if (Field.z > 0.02) {
		float f = saturate(Field.z);
		float yBand = 0.44 + 0.07 * sin(gt * 3.1);
		float tear = saturate(1.0 - abs(i.uv.y - yBand) * 38.0);
		float2 shearUv = i.uv + float2((i.uv.y > yBand ? 1.0 : -1.0) * 0.0055 * tear * f, 0.0);
		col = lerp(col, Tex.SampleLevel(SL, shearUv, 0).rgb, tear * f * 0.55);
		col = lerp(col, col * float3(0.52, 0.42, 0.32) + float3(0.28, 0.18, 0.08), tear * f * 0.75);
	}
	if (Field.w > 0.02) {
		float k = saturate(Field.w);
		float2 d = (i.uv - 0.5) * asp;
		float rimF = smoothstep(0.36, 0.84, length(d));
		float rime = fbmSky(i.uv * 22.0) * rimF;
		col = lerp(col, col * float3(0.80, 0.91, 1.02) + float3(0.02, 0.04, 0.07), k * 0.20);
		col += float3(0.76, 0.90, 1.0) * smoothstep(0.35, 0.78, rime) * k * 0.18;
	}
	return float4(saturate(col), 1);
}

float4 PSCut(QOut i) : SV_Target
{
	float4 o = PSGrade(i);
	float2 asp = float2(Screen.x * Screen.w, 1);
	float2 da = (i.uv - 0.5) * asp;
	float zpix = DepthMap.SampleLevel(SL, i.uv, 0).r;
	float3 acc = o.rgb;
	[unroll] for (int s = 1; s <= 3; s++) {
		float f = s * 0.007 * (0.28 + 0.72 * zpix);
		acc += Tex.SampleLevel(SL, i.uv + da * f, 0).rgb;
		acc += Tex.SampleLevel(SL, i.uv - da * f, 0).rgb;
	}
	acc *= (1.0 / 7.0);
	float farW = smoothstep(0.20, 0.78, zpix) * 0.28;
	o.rgb = lerp(o.rgb, lerp(o.rgb, acc, 0.55), farW);
	float2 q = da;
	float vig = saturate(1.0 - pow(length(q) * 1.18, 2.2));
	o.rgb *= lerp(0.78, 1.0, vig);
	return float4(saturate(o.rgb), 1);
}

float4 PSGradeTiny(QOut i) : SV_Target
{
	float3 scene = Tex.Sample(SL, i.uv).rgb;
	float y = dot(scene, float3(0.25, 0.5, 0.25));
	scene = lerp(y.xxx, scene, 1.06);
	float2 asp = float2(Screen.x * Screen.w, 1);
	float2 q = (i.uv - 0.5) * asp;
	scene *= 1. - saturate(dot(q, q) * 0.35) * 0.10;
	ThemeWorld(scene, i.uv, FogColor.a, Eye.w, 0);
	AirCraft(scene, i.uv, DepthMap.SampleLevel(SL, i.uv, 0).r, FogColor.a, Eye.w);
	WeatherFx(scene, i.uv, Extra.x, Eye.w);
	HourFx(scene, i.uv, Extra.y, Eye.w);
	{
		float crit = saturate(FxNow.x);
		float fairy = saturate(FxNow.y);
		float bolt = saturate(FxNow.z);
		if (crit > 0.005) {
			float r = length(q);
			float ang = atan2(q.y, q.x);
			float rays = pow(saturate(sin(ang * 24.0 + Eye.w * 12.0) * 0.5 + 0.5), 6.0) * smoothstep(0.18, 0.65, r);
			scene += float3(1.0, 0.88, 0.42) * (rays * 0.32 + smoothstep(0.28, 0.78, r) * 0.26) * crit;
		}
		if (fairy > 0.005) {
			float r = length(q);
			float ang = atan2(q.y, q.x);
			float3 prism = lerp(float3(1.0, 0.56, 0.92), float3(0.52, 0.92, 1.0), 0.5 + 0.5 * sin(ang * 3.0 - Eye.w * 3.8));
			scene += prism * smoothstep(0.24, 0.82, r) * 0.36 * fairy;
		}
		if (bolt > 0.005) scene += float3(0.62, 0.78, 1.0) * bolt * 0.22;
	}
	{
		float3 x = max(scene, 0.0) * 1.30;
		float3 aces = (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
		scene = lerp(saturate(scene), saturate(aces), 0.58);
	}
	if (Flood.z > 0.02) {
		float u = saturate(Flood.z);
		scene = lerp(scene, scene * float3(0.56, 0.84, 1.02) + float3(0.02, 0.07, 0.12), u * 0.42);
	}
	if (Field.x > 0.02) scene *= lerp(1.0, 0.72, saturate(Field.x) * saturate(length(q) * 1.1));
	if (Field.w > 0.02) scene = lerp(scene, scene * float3(0.75, 0.88, 1.0), saturate(Field.w) * 0.22);
	if (Field.z > 0.02) {
		float tear = saturate(1.0 - abs(i.uv.y - 0.42) * 40.0) * saturate(Field.z);
		scene = lerp(scene, scene * float3(0.45, 0.38, 0.3), tear * 0.8);
	}
	return float4(saturate(scene), 1);
}

// パネル。uv は矩形内 0..1。頂点色が塗り、p0/p1（または定数）が縁と寸法。
float4 PSUI(HOut i) : SV_Target
{
	float4 prm = i.p0.x > 0.5 ? i.p0 : Params;
	float3 brd = i.p0.x > 0.5 ? i.p1.rgb : Tint.rgb;
	float2 size = max(prm.xy, float2(2, 2));
	float rad = max(prm.z, 1);
	float2 p = (i.uv - 0.5) * size;
	float2 q = abs(p) - (size * 0.5 - rad);
	float d = length(max(q, 0)) + min(max(q.x, q.y), 0) - rad;
	float aa = 1.25;
	float body = saturate(0.5 - d / aa);
	float border = saturate(1.4 - abs(d) / aa) * body;
	float sheen = pow(saturate(1 - i.uv.y), 2.2) * saturate(1 - abs(i.uv.x - 0.5) * 1.4);
	float inner = smoothstep(0, 10, -d) * (1 - smoothstep(0, 18, -d));
	float3 fill = i.c.rgb;
	float3 col = fill * (0.92 + sheen * 0.22);
	col *= 1 - inner * 0.18;
	col = lerp(col, brd, border * 0.85);
	float a = body * prm.w;
	return float4(col * a, a);
}

// 天候・濡れ飛び散り。CPU の m_parts を通さず、CS で進めて既存 GSP で広げる。
struct WxGpu
{
	float4 p;     // xyz
	float4 vel;   // xyz 速度 w=伸び
	float4 sz;    // x=大きさ y=形 z=寿命 w=最大寿命
	float4 c;
	float4 extra; // x=重力 y=抵抗 z=種別 w=終端サイズ
};
StructuredBuffer<WxGpu> WxDraw : register(t11);
RWStructuredBuffer<WxGpu> WxSim : register(u0);
struct WxBody {
	float4 p;    // xyz 足元 w 身長
	float4 v;    // xyz 移動速度 w 体幅スケール(girth)
	float4 sway; // xy 裾・体の揺れ＆局所風ベクトル(ワールドXZ) z スカート/衣装量 w 個体位相
};
StructuredBuffer<WxBody> WxAct : register(t12);
StructuredBuffer<float> WxH : register(t13);
cbuffer WxParm : register(b5)
{
	float4 WxFwd;  // xyz カメラ前 w=カットシーン床フラグ
	float4 WxSide; // xyz カメラ横 w=残留濡れ(wetKeep)
	float4 WxWind; // xyz 風 w=突風
	float4 WxCnt;  // x=dt y=人数 z=粒数 w=作り直し
	float4 WxMix;  // x=飛び散り枠 y=天候 z=陽炎 w=降水量
};

uint WxPcg(uint v)
{
	v = v * 747796405u + 2891336453u;
	uint w = ((v >> ((v >> 28u) + 4u)) ^ v) * 277803737u;
	return (w >> 22u) ^ w;
}
float WxRnd(inout uint s)
{
	s = WxPcg(s);
	return (s & 0xFFFFFFu) / 16777216.0;
}

float WxHeight(float x, float z)
{
	if (WxFwd.w > 0.5) {
		if (abs(x) < 20.0 && abs(z) < 20.0) return 0.0;
		return -99.0;
	}
	int ix = (int)floor(x);
	int iz = (int)floor(z);
	if (ix < 0 || iz < 0 || ix > 63 || iz > 63) return -99.0;
	return WxH[iz * 64 + ix];
}

float WxCouple(float kind)
{
	if (kind > 0.5 && kind < 1.5) return 0.72;
	if (kind > 1.5 && kind < 2.5) return 0.86;
	if (kind > 2.5 && kind < 3.5) return 0.50;
	if (kind > 3.5 && kind < 4.5) return 0.55;
	if (kind > 4.5 && kind < 5.5) return 0.22;
	if (kind > 5.5 && kind < 6.5) return 0.92;
	if (kind > 6.5 && kind < 7.5) return 0.65;
	if (kind > 7.5 && kind < 8.5) return 0.38;
	if (kind > 9.5 && kind < 10.5) return 0.70;
	if (kind > 10.5 && kind < 11.5) return 0.35;
	if (kind > 12.5 && kind < 13.5) return 0.26;
	if (kind > 13.5 && kind < 14.5) return 0.0;
	return 0.20;
}

// キャラ・アバターの高さ yk (0..1) と方位角 ang における表面位置（スカート裾や上体の風揺れに追従）
float3 WxCharSurfPos(WxBody a, float yk, float ang, out float2 swayVelXZ)
{
	float ht = max(a.p.w, 0.5);
	float girth = clamp(a.v.w > 0.1 ? a.v.w : 1.0, 0.65, 1.85);
	float skirt = saturate(a.sway.z);
	float rad = 0.13;
	if (yk > 0.80) {
		rad = lerp(0.11, 0.075, saturate((yk - 0.80) / 0.20));
	} else if (yk > 0.54) {
		float u = (yk - 0.54) / 0.26;
		rad = lerp(0.14, 0.20, sin(u * 3.14159265));
	} else if (yk > 0.24) {
		// 腰〜スカート裾：スカート着用時は下端ほど広がり、風で大きく揺れる
		float u = saturate((0.54 - yk) / 0.30);
		rad = lerp(0.14, lerp(0.16, 0.33, skirt), pow(u, 0.85));
	} else {
		rad = lerp(0.095, 0.125, saturate(yk / 0.24));
	}
	rad *= girth;

	// スカート裾の揺れ重み（腰下 0.22〜0.52 で最大）＋上体の風傾き（WindLean 相当）
	float hemW = smoothstep(0.56, 0.26, yk) * smoothstep(0.12, 0.25, yk) * lerp(0.28, 1.35, skirt);
	float bodyLeanW = yk * yk * 0.42;
	float phSeed = frac(a.p.x * 0.37 + a.p.z * 0.61) * 6.2831853;
	float ph = Eye.w * 4.4 + phSeed + ang * 0.6;
	float osc = 0.82 + 0.28 * sin(ph);
	float dOsc = 4.4 * 0.28 * cos(ph);
	float2 shiftXZ = a.sway.xy * (hemW * osc + bodyLeanW);
	swayVelXZ = a.sway.xy * (hemW * dOsc);

	float3 radial = float3(cos(ang), 0.0, sin(ang)) * rad;
	return a.p.xyz + float3(shiftXZ.x, ht * yk, shiftXZ.y) + radial;
}

void WxBirthSky(inout WxGpu o, uint seed, float wx, float3 eye, float3 fwd, float3 side, float3 wind, float gust)
{
	// WxMix.w = カメラから注視点（キャラ・盤面中心）までの距離。
	// カメラ回転やズーム（遠景〜キャラ密着アップ）に関わらず、注視点周囲360°の円柱空間とカメラ手前空間の両方に雨を降らせ、
	// 空中で手前切れせず床・キャラまで確実に到達させる。
	float camDist = clamp(WxMix.w > 0.5 ? WxMix.w : 10.0, 1.2, 65.0);
	float3 focus = eye + fwd * camDist;
	float modePick = WxRnd(seed);
	float targetFloorY = focus.y - 0.8;
	if (modePick < 0.74) {
		// 注視点（キャラ・舞台）を中心とする360°等方ボリューム：カメラを180°反転しても全く同じ密度でキャラと床に雨が降り注ぐ
		float radMax = clamp(camDist * 0.78, 3.8, 22.0);
		float ang = WxRnd(seed) * 6.2831853;
		float rad = sqrt(WxRnd(seed)) * radMax;
		float px = focus.x + cos(ang) * rad;
		float pz = focus.z + sin(ang) * rad;
		float gy0 = WxHeight(px, pz);
		targetFloorY = (gy0 > -90.0) ? gy0 : (focus.y - 0.8);
		float skyTop = max(targetFloorY, focus.y - 0.8) + 2.2 + WxRnd(seed) * 13.5;
		o.p.xyz = float3(px, skyTop, pz);
	} else {
		// カメラ近傍〜中間レイヤー：引きカメラでも手前から奥まで途切れず、寄りカメラ（camDist=2m）でも手前0.7mから自然に降る
		float nearMax = clamp(camDist * 0.88, 2.4, 15.0);
		float along = 0.75 + WxRnd(seed) * nearMax;
		float latSpan = clamp(along * 0.82 + 1.6, 2.2, 12.5);
		float lat = (WxRnd(seed) * 2.0 - 1.0) * latSpan;
		float3 baseP = eye + fwd * along + side * lat;
		float gy0 = WxHeight(baseP.x, baseP.z);
		targetFloorY = (gy0 > -90.0) ? gy0 : (focus.y - 1.5);
		float up = -0.6 + WxRnd(seed) * 9.5;
		o.p.xyz = float3(baseP.x, max(baseP.y + up, targetFloorY + 1.5), baseP.z);
	}
	o.p.w = 1;
	o.extra.z = wx;
	float jig = 1.0 + gust * 0.28;
	if (wx > 0.5 && wx < 1.5) {
		float sp = 11.5 + WxRnd(seed) * 5.0;
		o.vel = float4(wind.x * 0.92 * jig + WxRnd(seed) * 0.8 - 0.4, -sp, wind.z * 0.92 * jig + WxRnd(seed) * 0.8 - 0.4, 0.048);
		o.sz = float4(0.026, 0, 2.2, 2.2);
		o.c = float4(0.76, 0.88, 1, 0.88);
		o.extra.xyw = float3(16.0, 0.12, 0.018);
	} else if (wx > 4.5 && wx < 5.5) {
		float sp = 15.5 + WxRnd(seed) * 6.0;
		o.vel = float4(wind.x * 1.12 * jig + WxRnd(seed) * 0.8 - 0.4, -sp, wind.z * 1.12 * jig + WxRnd(seed) * 0.8 - 0.4, 0.058);
		o.sz = float4(0.024, 0, 2.1, 2.1);
		o.c = float4(0.76, 0.88, 1, 0.92);
		o.extra.xyw = float3(16.0, 0.12, 0.016);
		o.extra.z = 2;
	} else if (wx > 1.5 && wx < 2.5) {
		o.vel = float4(wind.x * 0.50 * jig + WxRnd(seed) * 0.6 - 0.3, -1.8 + WxRnd(seed) * 1.0 + wind.y * 0.12, wind.z * 0.50 * jig + WxRnd(seed) * 0.6 - 0.3, 0);
		o.sz = float4(0.055, 2, 4.5, 4.5);
		o.c = float4(0.96, 0.98, 1, 1);
		o.extra.xyw = float3(0.8, 0.35, 0.04);
		o.extra.z = 3;
	} else if (wx > 2.5 && wx < 3.5) {
		o.vel = float4(wind.x * 0.55 * jig + WxRnd(seed) * 0.5 - 0.25, -2.6 + WxRnd(seed) * 1.4 + wind.y * 0.2, wind.z * 0.55 * jig + WxRnd(seed) * 0.5 - 0.25, 0.02);
		o.sz = float4(0.04, 0, 3.6, 3.6);
		o.c = float4(0.85, 0.4, 0.18, 1);
		o.extra.xyw = float3(1.6, 0.25, 0.025);
		o.extra.z = 4;
	} else if (wx > 6.5 && wx < 7.5) {
		o.vel = float4(wind.x * 0.22 * jig + WxRnd(seed) * 0.4 - 0.2, -18.0 + WxRnd(seed) * 5.0, wind.z * 0.22 * jig + WxRnd(seed) * 0.4 - 0.2, 0.02);
		o.sz = float4(0.048, 7, 2.0, 2.0);
		o.c = float4(0.9, 0.95, 1, 1);
		o.extra.xyw = float3(22.0, 0.05, 0.04);
		o.extra.z = 5;
	} else if (wx > 5.5 && wx < 6.5) {
		o.vel = float4(wind.x * 0.92 * jig, -2.2 + WxRnd(seed) * 1.6 + wind.y * 0.1, wind.z * 0.92 * jig, 0.04);
		o.sz = float4(0.032, 0, 2.2, 2.2);
		o.c = float4(0.92, 0.74, 0.38, 1);
		o.extra.xyw = float3(3.0, 0.2, 0.02);
		o.extra.z = 6;
	} else if (wx > 7.5 && wx < 8.5) {
		o.vel = float4(wind.x * 0.65 * jig + WxRnd(seed) * 0.6 - 0.3, -1.1 + WxRnd(seed) * 0.7 + wind.y * 0.18, wind.z * 0.65 * jig + WxRnd(seed) * 0.6 - 0.3, 0.01);
		o.sz = float4(0.06, 2, 4.8, 4.8);
		o.c = float4(1, 0.72, 0.8, 1);
		o.extra.xyw = float3(0.45, 0.3, 0.04);
		o.extra.z = 7;
	} else if (wx > 3.5 && wx < 4.5) {
		o.vel = float4(wind.x * 0.38 * jig + WxRnd(seed) * 0.4 - 0.2, WxRnd(seed) * 0.35 - 0.15 + wind.y * 0.08, wind.z * 0.38 * jig + WxRnd(seed) * 0.4 - 0.2, 0);
		o.sz = float4(0.14, 0, 3.5, 3.5);
		o.c = float4(0.78, 0.82, 0.86, 0.22);
		o.extra.xyw = float3(0, 0.15, 0.22);
		o.extra.z = 8;
	} else {
		float gy = WxHeight(o.p.x, o.p.z);
		if (gy > -90.0) o.p.y = gy + 0.1 + WxRnd(seed) * 0.5;
		o.vel = float4(wind.x * 0.2 * jig + WxRnd(seed) * 0.4 - 0.2, 0.8 + WxRnd(seed) * 1.0 + wind.y * 0.35, wind.z * 0.2 * jig + WxRnd(seed) * 0.4 - 0.2, 0.02);
		o.sz = float4(0.05, 0, 1.6, 1.6);
		o.c = float4(1, 0.7, 0.35, 0.45);
		o.extra.xyw = float3(-0.4, 0.2, 0.08);
		o.extra.z = 9;
	}
	float span = max(o.sz.w, 0.25) * (0.78 + WxRnd(seed) * 0.62);
	if (o.vel.y < -1.0) {
		float fallDist = max(o.p.y - (targetFloorY - 2.5), 4.0);
		float fallNeed = fallDist / max(3.5, -o.vel.y);
		// 風で斜めに流されるぶん風上へオフセットし、狙った注視点（キャラ・盤面）へ正確に降り注がせる
		float leadT = clamp(fallNeed * 0.62, 0.0, 1.45);
		o.p.xz -= float2(wind.x, wind.z) * leadT;
		// 空中で寿命切れして「手前で雨が終わる」現象を防ぐため、床下まで落ち切る寿命を確保
		span = clamp(max(span, fallNeed + 0.45), 0.9, 3.2);
		o.sz.w = span;
		o.sz.z = span * (0.42 + WxRnd(seed) * 0.58);
	} else {
		o.sz.w = span;
		o.sz.z = span * (0.15 + WxRnd(seed) * 0.85);
	}
}

void WxBirthDrip(inout WxGpu o, uint seed, float3 wind, float gust, float storm, float kind)
{
	uint n = (uint)max(WxCnt.y, 1.0);
	uint actIdx = seed % n;
	WxBody a = WxAct[actIdx];
	if (a.p.w < 0.05) {
		if (WxMix.y >= 0.5)
			WxBirthSky(o, seed, WxMix.y, Eye.xyz, WxFwd.xyz, WxSide.xyz, wind, gust);
		else {
			o.sz = 0; o.c = 0;
		}
		return;
	}
	float shed = kind;
	// 雨・強雨・残留濡れ（shed==1）：
	// 1) 降雨中は降り始めから頭・髪・肩・胸元で雨粒が弾ける繊細な半透明飛沫を発生させ「キャラに雨がかかっている」実感を出す
	// 2) 保水（a.sway.w）が溜まるにつれてスカート裾・袖口・毛先・顎先へ伝い集まり（kind=12）、半透明の雫としてポタポタ地面へ滴り落ちる（kind=13）
	if (shed < 1.5) {
		float actWet = saturate(a.sway.w);
		bool liveRain = (WxMix.y > 0.5 && WxMix.y < 1.5) || (WxMix.y > 4.5 && WxMix.y < 5.5) || (WxMix.y > 6.5 && WxMix.y < 7.5);
		if (liveRain && WxRnd(seed) < 0.36) {
			float hitAng = WxRnd(seed) * 6.2831853;
			float hitYk = (WxRnd(seed) < 0.58) ? (0.68 + WxRnd(seed) * 0.28) : (0.38 + WxRnd(seed) * 0.30);
			float2 swHit;
			float3 hitPos = WxCharSurfPos(a, hitYk, hitAng, swHit);
			float3 outDir = float3(cos(hitAng), 0.0, sin(hitAng));
			float bounceSpd = 0.35 + WxRnd(seed) * 0.75;
			o.p = float4(hitPos + float3(0.0, 0.015, 0.0), 1.0);
			o.vel = float4(outDir.x * bounceSpd + wind.x * 0.14 + a.v.x * 0.5, 0.65 + WxRnd(seed) * 0.85, outDir.z * bounceSpd + wind.z * 0.14 + a.v.z * 0.5, 0.008);
			float spLife = 0.20 + WxRnd(seed) * 0.14;
			o.sz = float4(0.0068 + WxRnd(seed) * 0.0024, 9.0, spLife, spLife);
			o.c = float4(0.84, 0.94, 1.0, 0.44);
			o.extra = float4(16.5, 0.32, 11.0, 0.0045);
			return;
		}
		if (actWet < 0.05 || WxRnd(seed) > saturate(actWet * 1.35 + (liveRain ? 0.22 : 0.0))) {
			if (WxMix.y >= 0.5)
				WxBirthSky(o, seed, WxMix.y, Eye.xyz, WxFwd.xyz, WxSide.xyz, wind, gust);
			else {
				o.sz = 0; o.c = 0;
			}
			return;
		}
		float2 incDir = -wind.xz * 0.28 - a.sway.xy * 1.4;
		float baseAng = (dot(incDir, incDir) > 1e-4) ? atan2(incDir.y, incDir.x) : (WxRnd(seed) * 6.2831853);
		float ang = baseAng + (WxRnd(seed) - 0.5) * 4.4;
		float route = WxRnd(seed);
		float skirt = saturate(a.sway.z);
		float yStart = 0.42;
		float detachY = 0.26;
		if (route < 0.52) {
			// スカート下部 → 風で揺れるスカート裾先へ集まって滴る
			yStart = lerp(0.42, 0.34, skirt) + WxRnd(seed) * 0.12;
			detachY = lerp(0.30, 0.22, skirt) + WxRnd(seed) * 0.04;
		} else if (route < 0.72) {
			// 前腕・袖 → 袖口・指先
			yStart = 0.54 + WxRnd(seed) * 0.10;
			detachY = 0.43 + WxRnd(seed) * 0.06;
		} else if (route < 0.90) {
			// 髪・顎 → 毛先・顎先
			yStart = 0.80 + WxRnd(seed) * 0.09;
			detachY = 0.70 + WxRnd(seed) * 0.05;
		} else {
			// すね → ブーツ・足首
			yStart = 0.20 + WxRnd(seed) * 0.10;
			detachY = 0.06 + WxRnd(seed) * 0.06;
		}
		if (yStart < detachY + 0.04) yStart = detachY + 0.04;
		float2 swV;
		float3 pos0 = WxCharSurfPos(a, yStart, ang, swV);
		o.p = float4(pos0, 1.0);
		o.vel = float4(a.v.x * 0.5 + swV.x, -0.28, a.v.z * 0.5 + swV.y, 0.006);
		float slideLife = 0.65 + WxRnd(seed) * 0.45;
		o.sz = float4(0.0055 + WxRnd(seed) * 0.0020, 9.0, slideLife, slideLife);
		o.c = float4(0.82, 0.92, 1.0, 0.22 * actWet);
		// extra.x: 整数部=actIdx, 小数部=detachY*0.9 / extra.y=現在高さyk / extra.z=12(表面流下中) / extra.w=方位角ang
		o.extra = float4((float)actIdx + clamp(detachY, 0.04, 0.92) * 0.9, yStart, 12.0, ang);
		return;
	}
	float pick = WxRnd(seed);
	float ang = WxRnd(seed) * 6.2831853;
	float yk = (pick < 0.55) ? (0.30 + WxRnd(seed) * 0.35) : (0.72 + WxRnd(seed) * 0.22);
	float2 swV2;
	float3 pos = WxCharSurfPos(a, yk, ang, swV2);
	float3 side = float3(cos(ang), 0.0, sin(ang));
	o.p = float4(pos, 1);
	o.vel = float4(side * 0.14 + float3(wind.x, 0.0, wind.z) * (0.18 + gust * 0.12) + a.v.xyz * 0.6 + float3(swV2.x, -1.2, swV2.y), 0.03);
	o.sz = float4(0.016, 0, 1.5, 1.5);
	o.c = float4(0.78, 0.90, 1.0, 0.9);
	o.extra = float4(10.0, 0.2, 1.0, 0.008);
	if (shed > 1.5 && shed < 2.5) {
		o.c = float4(0.96, 0.98, 1.0, 0.95);
		o.sz = float4(0.02, 2.0, 2.4, 2.4);
		o.vel.y = -0.65 - WxRnd(seed) * 0.35;
		o.extra = float4(1.2, 0.35, 3.0, 0.012);
	} else if (shed > 2.5 && shed < 3.5) {
		o.c = float4(0.45, 0.34, 0.28, 0.9);
		o.sz = float4(0.018, 0.0, 2.2, 2.2);
		o.vel.y = -0.85 - WxRnd(seed) * 0.4;
		o.extra = float4(2.2, 0.3, 4.0, 0.01);
	} else if (shed > 3.5) {
		// 酷暑の汗の滴り（立体涙滴で下へ伝い落ちる）
		o.c = float4(0.98, 0.95, 0.90, 0.78);
		o.sz = float4(0.012, 9.0, 1.2 + WxRnd(seed) * 0.5, 1.5);
		o.sz.w = o.sz.z;
		o.vel = float4(a.v.x * 0.5, -0.25 - WxRnd(seed) * 0.20, a.v.z * 0.5, 0.012);
		o.extra = float4(8.5, 0.18, 13.0, 0.010);
	}
}

[numthreads(64, 1, 1)]
void CSWx(uint3 dtid : SV_DispatchThreadID)
{
	uint id = dtid.x;
	uint n = (uint)WxCnt.z;
	if (id >= n) return;
	float dt = min(WxCnt.x, 0.05);
	float wx = WxMix.y;
	float wetKeep = WxSide.w;
	float3 wind = WxWind.xyz;
	float gust = WxWind.w;
	uint seed = id * 1973u + (uint)(Eye.w * 4096.0) * 17u + 1u;
	WxGpu o = WxDraw[id];
	if (wx < 0.5 && WxMix.z < 0.28 && wetKeep < 0.08) {
		o.sz.x = 0; o.c.a = 0; o.sz.z = 0;
		WxSim[id] = o;
		return;
	}
	uint dripN = (uint)WxMix.x;
	int reset = WxCnt.w > 0.5;
	float shed = 0.0;
	if ((wx > 0.5 && wx < 1.5) || (wx > 4.5 && wx < 5.5) || (wx > 6.5 && wx < 7.5)) shed = 1.0;
	else if (wx > 1.5 && wx < 2.5) shed = 2.0;
	else if (wx > 2.5 && wx < 3.5) shed = 3.0;
	else if (wx < 0.5 && wetKeep >= 0.08) shed = 1.0;
	else if (WxMix.z > 0.28) shed = 4.0;
	if (reset || o.sz.z <= 0.0 || o.sz.x < 0.0005) {
		if (id < dripN && shed > 0.5 && WxCnt.y > 0.5)
			WxBirthDrip(o, seed, wind, gust, wx > 4.5 && wx < 5.5 ? 1.0 : 0.0, shed);
		else if (wx < 0.5) {
			o.sz.x = 0; o.c.a = 0; o.sz.z = 0;
		} else
			WxBirthSky(o, seed, wx, Eye.xyz, WxFwd.xyz, WxSide.xyz, wind, gust);
		WxSim[id] = o;
		return;
	}
	float3 prev = o.p.xyz;
	int kindPre = (int)(o.extra.z + 0.1);

	// Stage 1 (kind == 12): キャラ・アバターの肌や衣装・風で揺れるスカート裾に沿って上から下へ流れ、裾先で膨らんでから離脱する
	if (kindPre == 12) {
		uint maxAct = (uint)max(WxCnt.y, 1.0);
		uint actIdx = min((uint)floor(o.extra.x + 0.001), maxAct - 1u);
		float detachY = saturate(frac(o.extra.x) / 0.9);
		WxBody a = WxAct[actIdx];
		float yk = o.extra.y;
		float ang = o.extra.w;
		float stormK = (wx > 4.5 && wx < 5.5) ? 1.35 : ((wx < 0.5) ? 0.62 : 1.0);
		// 端（裾・顎・袖）に近づくほど表面張力で少し減速して雫がぷっくり溜まる
		float nearTip = saturate((yk - detachY) / 0.07);
		float slideSpd = lerp(0.16, 0.46, nearTip) * stormK;
		yk -= slideSpd * dt;

		// 風とスカート裾の揺れ方向へ方位角 ang が自然に引き寄せられる（個体・部位ごとのばらつき込み）
		float2 goalDir = a.sway.xy * 3.8 + wind.xz * (0.10 + gust * 0.12);
		float goalLen = length(goalDir);
		if (goalLen > 0.015) {
			float2 curDir = float2(cos(ang), sin(ang));
			float2 gN = goalDir / goalLen;
			float turn = curDir.x * gN.y - curDir.y * gN.x;
			ang += turn * min(goalLen, 1.4) * (1.5 + saturate(a.sway.z) * 2.2) * dt;
		}

		float2 swVel;
		float yClamp = max(yk, detachY);
		float3 nextPos = WxCharSurfPos(a, yClamp, ang, swVel);
		// キャラが消えた／瞬間移動した場合、または裾・先端で溜まり終えたら自由落下（半透明の雫がポタポタ滴下 kind=13）へ遷移
		float actWetNow = saturate(a.sway.w);
		if (a.p.w < 0.05 || dot(nextPos - prev, nextPos - prev) > 3.5 || yk <= detachY - 0.022 || o.sz.z <= dt * 2.0) {
			float3 radial = float3(cos(ang), 0.0, sin(ang));
			float3 dropPos = (a.p.w >= 0.05 && dot(nextPos - prev, nextPos - prev) <= 3.5) ? nextPos : prev;
			o.p = float4(dropPos, 1.0);
			// 表面張力が切れて離れる瞬間は初速ほぼゼロから重力で加速するため「ポタポタ落ちる」自然なリズムになる
			float3 latVel = a.v.xyz * 0.72 + float3(swVel.x, 0.0, swVel.y) * 1.15
				+ radial * (0.03 + length(swVel) * 0.16)
				+ float3(wind.x, 0.0, wind.z) * (0.08 + gust * 0.08);
			latVel.y = -0.16 - WxRnd(seed) * 0.24;
			o.vel = float4(latVel, 0.008);
			float fallLife = 0.95 + WxRnd(seed) * 0.35;
			o.sz = float4(0.0072 + WxRnd(seed) * 0.0028, 9.0, fallLife, fallLife);
			o.c = float4(0.84, 0.94, 1.0, lerp(0.32, 0.56, actWetNow));
			o.extra = float4(11.8, 0.15, 13.0, 0.0075);
			WxSim[id] = o;
			return;
		}

		float3 surfVel = (nextPos - prev) / max(dt, 1e-3);
		float svLen = length(surfVel);
		if (svLen > 5.0) surfVel *= (5.0 / svLen);
		o.p = float4(nextPos, 1.0);
		o.vel = float4(surfVel, 0.006);
		o.sz.z -= dt;
		// 表面流下中はメッシュ側の透明水筋を邪魔しない繊細な半透明粒に抑え、端で雫を結ぶ
		o.sz.x = lerp(0.0075, 0.0052, nearTip);
		o.c.a = lerp(0.34, 0.16, nearTip) * actWetNow;
		o.extra.y = yk;
		o.extra.w = ang;
		WxSim[id] = o;
		return;
	}

	// Stage 3 リング波紋 (kind == 14): 地面の上で水平に広がりながら半透明に消える
	if (kindPre == 14) {
		o.sz.z -= dt;
		float tr = 1.0 - saturate(o.sz.z / max(o.sz.w, 1e-4));
		o.sz.x = lerp(0.016, o.extra.w, sqrt(tr));
		o.c.a = (1.0 - tr) * (1.0 - tr) * 0.52;
		if (o.sz.z <= 0.0) o.sz.x = 0;
		WxSim[id] = o;
		return;
	}

	float couple = WxCouple(o.extra.z);
	float follow = min(dt * (kindPre == 13 ? 1.15 : 2.15), 0.45);
	float2 wdir = length(wind.xz) > 0.01 ? normalize(wind.xz) : float2(1.0, 0.0);
	float sheet = 1.0 + (0.28 + gust * 0.42) * sin(dot(o.p.xz, wdir) * 0.34 - Eye.w * 4.2 + o.p.y * 0.18);
	o.vel.x += (wind.x * couple * sheet - o.vel.x) * follow;
	o.vel.z += (wind.z * couple * sheet - o.vel.z) * follow;
	o.vel.x += sin(o.p.z * 0.7 + Eye.w * 1.6) * dt * gust * (kindPre == 13 ? 0.55 : 1.15);
	o.vel.z += cos(o.p.x * 0.7 + Eye.w * 1.4) * dt * gust * (kindPre == 13 ? 0.55 : 1.15);
	if ((o.extra.z > 2.5 && o.extra.z < 4.5) || (o.extra.z > 6.5 && o.extra.z < 9.5))
		o.vel.y += wind.y * dt * 0.35;
	o.vel.y += AirLift() * dt * (kindPre == 13 ? 0.25 : 0.6);
	o.vel.y -= o.extra.x * dt;
	o.vel.xyz *= exp(-o.extra.y * dt);
	o.p.xyz += o.vel.xyz * dt;
	o.sz.z -= dt;
	float t = 1.0 - o.sz.z / max(o.sz.w, 1e-4);
	o.sz.x = lerp(o.sz.x, o.extra.w, saturate(t * 0.35));
	float a = saturate(o.sz.z / max(o.sz.w, 1e-4) * 3.0) * saturate(t * 8.0 + (kindPre == 13 ? 0.55 : 0.1));
	if (o.extra.z > 7.5 && o.extra.z < 8.5) a *= 0.22;
	if (o.sz.y > 8.5 && o.sz.y < 9.5) a *= 0.46;
	o.c.a = a;
	int kind = (int)(o.extra.z + 0.1);
	// 空から降る雨粒（kind==1,2）がキャラクターの頭・肩・身体に当たった瞬間、繊細な半透明飛沫（shape=9）となって弾ける
	if ((kind == 1 || kind == 2) && o.vel.y < -1.0 && WxCnt.y > 0.5) {
		uint nActHit = min((uint)WxCnt.y, 16u);
		[loop] for (uint ai = 0u; ai < nActHit; ai++) {
			WxBody ab = WxAct[ai];
			float ht = ab.p.w;
			if (ht < 0.35) continue;
			float girth = clamp(ab.v.w > 0.1 ? ab.v.w : 1.0, 0.65, 1.85);
			float rHit = 0.27 * girth;
			float2 dXZ = o.p.xz - (ab.p.xz + ab.sway.xy * 0.25);
			if (dot(dXZ, dXZ) < rHit * rHit && o.p.y <= ab.p.y + ht * 1.02 && prev.y >= ab.p.y + ht * 0.44) {
				float hitAng = (dot(dXZ, dXZ) > 1e-5) ? atan2(dXZ.y, dXZ.x) : (WxRnd(seed) * 6.2831853);
				float sp = 0.45 + WxRnd(seed) * 0.90;
				o.p.y = clamp(o.p.y, ab.p.y + ht * 0.48, ab.p.y + ht * 1.00);
				o.vel = float4(cos(hitAng) * sp + wind.x * 0.14, 0.70 + WxRnd(seed) * 0.90, sin(hitAng) * sp + wind.z * 0.14, 0.008);
				o.sz = float4(0.0072, 9.0, 0.20, 0.20);
				o.c = float4(0.84, 0.94, 1.0, 0.45);
				o.extra = float4(17.0, 0.32, 11.0, 0.0045);
				kind = 11;
				break;
			}
		}
	}
	if (((kind >= 1 && kind <= 7) || kind == 10 || kind == 13) && o.vel.y < 0.0) {
		float gy = WxHeight(o.p.x, o.p.z);
		if (gy > -90.0 && prev.y > gy + 0.015 && o.p.y <= gy + 0.035) {
			if (kind == 13) {
				// キャラ・裾から落ちた水滴の着地：水平波紋リング（shape=10）と繊細な半透明王冠飛沫（shape=9）を作る
				if (WxRnd(seed) < 0.58) {
					o.p.y = gy + 0.022;
					o.vel = 0;
					float rLife = 0.28 + WxRnd(seed) * 0.12;
					o.sz = float4(0.016, 10.0, rLife, rLife);
					o.c = float4(0.84, 0.94, 1.0, 0.50);
					o.extra = float4(0.0, 0.0, 14.0, 0.09 + WxRnd(seed) * 0.04);
				} else {
					o.p.y = gy + 0.026;
					float ang = WxRnd(seed) * 6.2831853;
					float sp = 0.45 + WxRnd(seed) * 0.95;
					o.vel = float4(cos(ang) * sp + wind.x * 0.12, 0.95 + WxRnd(seed) * 0.95, sin(ang) * sp + wind.z * 0.12, 0.009);
					o.sz = float4(0.0075, 9.0, 0.20, 0.20);
					o.c = float4(0.84, 0.94, 1.0, 0.46);
					o.extra = float4(18.0, 0.35, 11.0, 0.005);
				}
			} else if (kind == 1 || kind == 2 || kind == 10) {
				if (WxRnd(seed) < 0.32) {
					o.p.y = gy + 0.022;
					o.vel = 0;
					o.sz = float4(0.016, 10.0, 0.24, 0.24);
					o.c = float4(0.78, 0.90, 1.0, 0.48);
					o.extra = float4(0.0, 0.0, 14.0, 0.09 + WxRnd(seed) * 0.04);
				} else {
					o.p.y = gy + 0.032;
					float ang = WxRnd(seed) * 6.2831853;
					float sp = 0.65 + WxRnd(seed) * 1.35;
					o.vel = float4(cos(ang) * sp + wind.x * 0.18, 1.15 + WxRnd(seed) * 1.15, sin(ang) * sp + wind.z * 0.18, 0.012);
					o.sz = float4(0.009, 9.0, 0.22, 0.22);
					o.c = float4(0.80, 0.92, 1, 0.46);
					o.extra = float4(18.0, 0.3, 11.0, 0.005);
				}
			} else if (kind == 3) {
				o.p.y = gy + 0.03;
				o.vel = 0; o.extra.x = 0; o.sz.z = min(o.sz.z, 0.35);
			} else if (kind == 5 && o.sz.y > 6.5) {
				o.p.y = gy + 0.03;
				o.vel.y = -o.vel.y * 0.42;
				o.vel.xz *= 0.7;
				o.sz.y = 0;
			} else {
				o.sz.z = 0; o.sz.x = 0;
			}
		}
	}
	if (o.sz.z <= 0.0) o.sz.x = 0;
	WxSim[id] = o;
}

PinP VSPWX(uint id : SV_VertexID)
{
	WxGpu s = WxDraw[id];
	PinP o;
	o.p = s.p.xyz;
	o.vel = s.vel;
	o.sz = s.sz;
	o.c = s.c;
	return o;
}
