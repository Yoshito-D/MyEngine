static const float kArrowItem = -2.0f; // 円周に使う負の半径と区別する立体矢印の描画種別。

struct MapVertex {
   float4 position : SV_Position;
   float2 local : TEXCOORD0;                       // 球と矢印は視線の傾き、光点は正方形内の座標。
   nointerpolation float4 sphere : TEXCOORD1;      // 球の中心と半径（m）。半径0は光点、負は円周または立体矢印。
   nointerpolation float4 tint : TEXCOORD2;        // 線形RGBA色。
   nointerpolation float4 axisX : TEXCOORD3;       // XYZは球または矢印のX軸、Wは発光の強調度。
   nointerpolation float4 axisY : TEXCOORD4;       // XYZは球または矢印のY軸、WはUIピクセルあたりのサンプル数。
   nointerpolation float4 aperture : TEXCOORD5;   // XYは円の中心、Zは半径（UIピクセル）、Wは近クリップ距離（m）。
   nointerpolation float4 arrowAxisZAndScale : TEXCOORD6; // XYZは矢印のZ軸、Wは矢印の単位寸法に対応する長さ（m）。
};
