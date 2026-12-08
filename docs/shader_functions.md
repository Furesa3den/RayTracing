# シェーダー関数リファレンス（ファイル別）

対象: `CelShading/Celshading/assets/shaders/` 内の全 HLSL / HLSLI ファイル。
各ファイルの役割、関数ごとの計算式、画面にもたらす結果を説明する。
定数の値を変えたときの影響は [shader_constants.md](shader_constants.md) にまとめている。

## 目次

1. [全体のレンダリングの流れ](#1-全体のレンダリングの流れ)
2. [Common.hlsli](#2-commonhlsli)
3. [RayGen.hlsl](#3-raygenhlsl)
4. [Miss.hlsl](#4-misshlsl)
5. [ClosestHit.hlsl](#5-closesthithlsl)
6. [Lighting.hlsli](#6-lightinghlsli)
7. [Fabric.hlsli](#7-fabrichlsli)
8. [Hair.hlsli](#8-hairhlsli)
9. [Fog.hlsli](#9-foghlsli)
10. [SimpleVS.hlsl / SimplePS.hlsl](#10-simplevshlsl--simplepshlsl)

---

## 1. 全体のレンダリングの流れ

DXR（DirectX Raytracing）のパイプラインで 1 ピクセルずつ色を決める。

```
RayGen ─ TraceRay ─┬─ 当たった → ClosestHit / ClosestHit_Hair / ClosestHit_Eye
                   │      ├ UV・法線補間、ray cone による LOD 推定
                   │      ├ 布/髪のディテール適用
                   │      ├ 環境光 + 平行光 + スポットライト（影レイ）
                   │      ├ 鏡面反射レイ（ClosestHit のみ、深度 1 まで）
                   │      ├ 距離/高さフォグ
                   │      └ ボリュームフォグ（光芒、プライマリレイのみ）
                   └─ 外れた  → Miss（空グラデーション + フォグ + 光芒）
影レイ: 外れたら ShadowMiss が isShadowed=false にする（遮蔽なし）
```

| ファイル | 種別 | 役割 |
| :--- | :--- | :--- |
| `Common.hlsli` | 共通ヘッダ | 定数、ライト/マテリアル構造体、定数バッファ、ペイロード |
| `RayGen.hlsl` | レイ生成 | ピクセルごとにカメラレイを発射し、結果を出力テクスチャへ書く |
| `Miss.hlsl` | ミス | 背景（空）の色と、影レイの「遮蔽なし」通知 |
| `ClosestHit.hlsl` | ヒット | 表面情報の取得と最終色の合成（通常/髪/目の 3 種） |
| `Lighting.hlsli` | ヘッダ | 影レイ、平行光、スポットライト（通常/髪用） |
| `Fabric.hlsli` | ヘッダ | 布の織り目、Wrap/Oren-Nayar 拡散、Sheen |
| `Hair.hlsli` | ヘッダ | 毛束ディテール、Kajiya-Kay ハイライト、髪リム |
| `Fog.hlsli` | ヘッダ | 距離/高さフォグ、空フォグ、ボリュームフォグ |
| `SimpleVS.hlsl` / `SimplePS.hlsl` | ラスタライズ | テクスチャを貼るだけの単純な描画 |

---

## 2. Common.hlsli

全シェーダーが読み込む共通ヘッダ。関数は無く、定数・構造体・定数バッファを定義する。
定数の意味は [shader_constants.md](shader_constants.md) を参照。

### 構造体

| 構造体 | メンバ | 内容 |
| :--- | :--- | :--- |
| `DirectionalLight` | `Direction`, `Intensity`, `Color` | 平行光。`Direction` は光の進行方向（光源へ向かう向きは `-Direction`） |
| `SpotLight` | `Position`, `Range`, `Direction`, `InnerCos`, `OuterCos`, `Color`, `Intensity` | スポットライト。角度は cos 値で保持する（比較が内積だけで済むため） |
| `MaterialParam` | `emissive`, `roughness`, `metallic`, `specularScale`, `sheen`, `wrap`, `sheenColor`, `fabricFreq` | メッシュごとのマテリアル（ローカルルートシグネチャの `b0, space1`） |
| `RayPayload` | `Color`, `Depth` | レイの結果色と再帰深度。`Depth` が 0 ならプライマリレイ |
| `ShadowPayload` | `isShadowed` | 影レイ用。初期値 `true`、Miss で `false` になる |

### `MaterialParam` の各項目が画面に与える影響

| 項目 | 使用箇所 | 値を上げると |
| :--- | :--- | :--- |
| `emissive` | `ClosestHit` | 光源に関係なく加算される自己発光色が明るくなる |
| `roughness` | 拡散（Oren-Nayar）、鏡面、反射 | ハイライトが広く弱くなり、反射が弱まり、拡散がマットになる |
| `metallic` | 拡散、鏡面色、フレネル F0 | 拡散が減り、ハイライトと反射が Albedo 色に染まる |
| `specularScale` | 鏡面、反射、髪ハイライト | ハイライトと反射が強くなる。髪では 0 以下でハイライトが完全に消える |
| `sheen` | Sheen、髪リム | 輪郭の起毛光沢が強くなる。0 以下で無効 |
| `wrap` | Wrap Diffuse、裏面判定 | 陰影の境界が柔らかくなり、光が影側へ回り込む |
| `sheenColor` | Sheen、髪リム | 輪郭光沢の色味 |
| `fabricFreq` | `ApplyFabricDetail` | 織り目が細かくなる。0 以下で織り目処理自体をスキップ |

### 定数バッファ `RayTracingCB`（`b0`）

`g_ViewInv`（ビュー逆行列）、`g_ProjInv`（投影逆行列）、`g_DirLight`、`g_spotLight[SPOT_LIGHT_COUNT]`、`g_AmbientColor`。
CPU 側の構造体とレイアウトが一致している必要がある。`SPOT_LIGHT_COUNT` を変えるときは CPU 側も同時に変更する。

---

## 3. RayGen.hlsl

### `RayGen()`

ピクセルごとにカメラから 1 本のレイを撃つ。

1. ピクセル中心を NDC（-1～1）へ変換する。

   `ndc = ((index + 0.5) / dimensions) * 2 - 1`、その後 `ndc.y = -ndc.y`（画面の Y は下向きなので反転）

2. 投影逆行列で画面上の点をビュー空間へ戻す。

   `target = g_ProjInv * (ndc, 1, 1)`、`target.xyz /= target.w`

3. ビュー逆行列でワールド空間へ変換する。始点はカメラ位置 `g_ViewInv * (0,0,0,1)`。
4. 方向 = `normalize(targetWorld - originWorld)`。
5. `TraceRay` を発射し、`payload.Color` を `g_Output[launchIndex]` に書き込む。

**背面カリング（`CULL_BACK_FACES`）**: 1 のとき `RAY_FLAG_CULL_BACK_FACING_TRIANGLES` を付け、レイに背を向けた三角形を無視する。
裏返した内張りメッシュ（スカートのチェック柄など）が手前に出るノイズを防ぐ。外側の面が欠けて見えるときは 0 にする。
値を変えたら再コンパイルが必要。

---

## 4. Miss.hlsl

### `Miss(inout RayPayload)`（Miss シェーダー番号 0）

レイが何にも当たらなかったときの背景色を決める。

- `t = rayDir.y * 0.5 + 0.5`（下向き 0、水平 0.5、真上 1）
- `sky = lerp(SKY_HORIZON_COLOR, SKY_ZENITH_COLOR, t)`
- `ApplySkyFog` で地平線付近をフォグ色へ寄せる。
- プライマリレイ（`Depth == 0`）だけ `EvaluateVolumetricLight` を `VOLFOG_MAX_DISTANCE` まで計算し、スポットライトの光芒を加算する。

結果: 下から上へ灰色から青へ変わる空。地平線付近は暗いフォグ色に沈む。

### `ShadowMiss(inout ShadowPayload)`（Miss シェーダー番号 1）

影レイがライトまで何にも当たらなかったときに `isShadowed = false` を書く。
影レイは `RAY_FLAG_SKIP_CLOSEST_HIT_SHADER` で撃つので、遮蔽物に当たった場合は何も書かれず初期値 `true` のまま残る。

---

## 5. ClosestHit.hlsl

### 5.1 バインディング

| 名前 | レジスタ | 内容 |
| :--- | :--- | :--- |
| `g_Scene` | `t0` | TLAS（影/反射レイ用） |
| `g_DiffuseTex` | `t1, space1` | ベースカラーテクスチャ |
| `g_Vertices` | `t2, space1` | 頂点バッファ（60 byte の `Vertex`） |
| `g_Indices` | `t3, space1` | インデックスバッファ（uint32） |
| `g_Sampler` | `s0, space1` | サンプラー |
| `g_Material` | `b0, space1` | メッシュごとの `MaterialParam` |

### 5.2 `MeshColor(uint id)`（診断用）

ID から見分けやすい色を作る。

```
h = frac(id * 0.618034)                       // 黄金比の共役で色相を均等にずらす
rgb = saturate(abs(frac(h + (1, 2/3, 1/3)) * 6 - 3) - 1)   // 色相→RGB（彩度・明度 1）
```

隣り合う ID でも色相が大きく離れる。

### 5.3 `FetchHitSurface(attr)`

ヒットした三角形から、ライティングに必要な情報（`HitSurface`）を作る。

1. **ワールド座標**: `WorldRayOrigin() + WorldRayDirection() * RayTCurrent()`
2. **頂点取得**: `PrimitiveIndex() * 12` バイト位置から 3 個の uint32 インデックスを読み、頂点 v0〜v2 を取得。
3. **バリセントリック補間**: `bary = (1 - x - y, x, y)`。UV、法線、接線を `v0*bary.x + v1*bary.y + v2*bary.z` で補間。
4. **ray cone による LOD 推定**。ラスタライズと違い隣接ピクセルとの UV 差分が無いので、カメラの 1 ピクセル分の広がりを円錐とみなして求める。

   | 量 | 式 |
   | :--- | :--- |
   | ワールド面積×2 | `worldArea2 = length(cross(p1-p0, p2-p0))` |
   | 幾何法線 | `geoNormal = cross / worldArea2` |
   | UV 面積×2（テクセル²） | `uvArea2 = abs(e1.x*e2.y - e1.y*e2.x) * texW * texH` |
   | Δ | `0.5 * log2(uvArea2 / worldArea2)`（ワールド 1 単位あたりのテクセル数の log2） |
   | 広がり角 | `spreadAngle = atan(2 * tan(fovY/2) / 画面高さ)`（`tan(fovY/2) = g_ProjInv[1][1]`） |
   | 円錐の幅 | `coneWidth = spreadAngle * RayTCurrent()` |
   | 斜め補正 | `cosTheta = max(abs(dot(geoNormal, rayDir)), GRAZING_COS_MIN)` |
   | LOD | `max(Δ + log2(coneWidth / cosTheta), 0)` |

   遠い面、斜めに見る面ほど LOD が大きくなり、テクスチャがぼける（ミップの粗い段階を使う）。
   拡大時の負の LOD は 0（最も細かいミップ）に切り上げる。
5. **法線のワールド変換**: `normalize(mul(objectNormal, (float3x3)WorldToObject3x4()))`。逆転置行列を右から掛けることで、非一様スケールでも法線が崩れない。
6. **テクスチャ取得**: `SampleLevel(sampler, UV, LOD)` で Albedo を得る。
7. **接線のワールド変換**: `mul((float3x3)ObjectToWorld3x4(), objectTangent)`。

### 5.4 `ClosestHit`（通常マテリアル：肌・服・小物）

処理順:

1. `FetchHitSurface`
2. `ApplyFabricDetail`（`fabricFreq > 0` のときだけ作用。法線と Albedo を変更）
3. `DEBUG_VIEW` による診断表示（0 以外なら色を出して終了）
4. **環境光**: `finalColor = (Albedo + ambSheen) * g_AmbientColor + emissive`
   - `ambSheen` は `EvaluateAmbientSheen`（輪郭にうっすら乗る起毛光沢）
5. **直接光**: 平行光 `EvaluateDirectionalLight` と、全スポットライトの `EvaluateSpotLight` を加算
6. **鏡面反射レイ**:
   - `smoothness = saturate(1 - roughness)`
   - `reflectStrength = smoothness² * specularScale`
   - `Depth < MAX_REFLECTION_DEPTH`（=1）かつ `reflectStrength > REFLECT_STRENGTH_MIN` のとき発射
   - Schlick フレネル: `F0 = lerp(0.04, Albedo, metallic)`、`fresnel = F0 + (1 - F0) * (1 - NdotV)^5`
   - 始点 = `WorldPos + Normal * REFLECT_NORMAL_BIAS`、方向 = `reflect(rayDir, Normal)`
   - 加算量 = `反射色 * fresnel * reflectStrength`
   - 反射先のヒットはプライマリでない（`Depth = 1`）ので、さらなる反射と光芒は計算されない。
7. **フォグ**: `ApplyFog(finalColor, RayTCurrent(), WorldPos)`
8. **光芒**: `Depth == 0` のときだけ `EvaluateVolumetricLight` を加算（フォグ後に足すことで二重に減衰させない）

結果: 滑らかな面は周囲を映し、正面は弱く縁で強く映る。粗い面や `specularScale` が小さい面は反射レイを撃たない。

### 5.5 診断表示 `DEBUG_VIEW`

| 値 | 表示内容 | 用途 |
| :--- | :--- | :--- |
| 0 | 通常 | |
| 1 | メッシュ（`InstanceID`）ごとの色 | メッシュの重なり・割り当ての確認 |
| 2 | `LOD / 8` をグレースケールで表示 | LOD 推定が効いているか確認。遠く・斜めほど明るい |
| 3 | 三角形ごとの色（`PrimitiveIndex + InstanceID * 100003`） | 同一位置の三角形の競合（細かい点状の混在）の確認 |
| 4 | 表面=緑、裏面=赤 | 手前に出ている裏向き三角形の確認 |

変更後は再コンパイルが必要。

### 5.6 `ClosestHit_Hair`（髪）

`ClosestHit` から以下を変えたもの。

- `ApplyFabricDetail` の代わりに `ApplyHairDetail`（毛束の凹凸と縦筋）
- スポットライトは `EvaluateSpotLight_Hair`（Kajiya-Kay ハイライトと髪リム）
- 鏡面反射レイを撃たない
- 光芒とフォグは同じ

### 5.7 `ClosestHit_Eye`（目）

- 布/髪のディテールなし、平行光なし、Sheen なし
- `finalColor = Albedo * g_AmbientColor` に、通常の `EvaluateSpotLight` だけを加算
- `emissive` は使わない。反射レイなし。フォグと光芒は適用する。

---

## 6. Lighting.hlsli

`SurfaceInfo` 構造体（ワールド座標、法線、接線、UV、視線方向、Albedo、マテリアル）を受け取ってライトの寄与を返す。

### `TraceShadowRay(scene, origin, normal, direction, maxDistance)`

- 始点を `normal * SHADOW_NORMAL_BIAS` だけ法線方向へずらし、自己交差（シャドウアクネ）を防ぐ。
- `RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH`（最初の遮蔽物で探索を打ち切る）と `RAY_FLAG_SKIP_CLOSEST_HIT_SHADER`（ヒットシェーダーを実行しない）で軽量化。
- 戻り値 `true` が影の中。

### `EvaluateDirectionalLight(surface, light, scene)`

```
NdotL  = max(dot(N, -light.Direction), 0)
影あり → 0
結果   = Albedo * light.Color * light.Intensity * NdotL
```

単純なランバート拡散のみ。鏡面、Wrap、Sheen は無い。`Intensity <= 0` なら即終了。
裏面でも影レイは撃つ（早期リターンはコメントアウトされている）が、`NdotL = 0` なので結果は 0。

### `EvaluateSpotLight(surface, light, scene)`

早期リターン順: `Intensity <= 0` → `distance > Range` → `rawNdotL + wrap <= 0` → `theta < OuterCos`。

| 項目 | 式 |
| :--- | :--- |
| 影判定 | `rawNdotL > 0` のときだけ影レイ（Wrap で回り込んだ裏側は影レイを撃たない）。Tmax はライトまでの距離 |
| 距離減衰 | `distAtten = saturate(1 - distance/Range)²` |
| 角度減衰 | `spotAtten = smoothstep(OuterCos, InnerCos, theta)`、`theta = dot(-L, light.Direction)` |
| 拡散 | `Albedo * (1 - metallic) * ComputeOrenNayarDiffuse(...)` |
| 鏡面（Blinn-Phong） | 下記 |
| Sheen | `EvaluateFabricSheen(N, V, Albedo, wrappedNdotL, Material)` |
| 合成 | `(diffuse + specular + sheen) * Color * Intensity * distAtten * spotAtten` |

Blinn-Phong 鏡面:

```
H         = normalize(L + V)
NdotH     = max(dot(N, H), 0)
smooth    = 1 - roughness
shininess = lerp(4, 128, smooth²)
specColor = lerp(white, Albedo, metallic)
specNorm  = (shininess + 8) / (8π)
specular  = specColor * NdotH^shininess * specNorm * smooth * specularScale * NdotL
```

粗いと指数が 4 に近づいて広く弱いハイライト、滑らかだと 128 に近づいて小さく鋭いハイライトになる。
非金属は白、金属は Albedo 色のハイライトになる。

### `EvaluateSpotLight_Hair(surface, light, scene)`

前半（早期リターン、影、距離/角度減衰）は `EvaluateSpotLight` と同じ。違いは次の 3 点。

- 拡散: Oren-Nayar を使わず `Albedo * (1 - metallic) * wrappedNdotL`
- 鏡面: `EvaluateHairSpecular`（Kajiya-Kay の 2 層ハイライト）
- リム: `EvaluateHairRim`（髪専用の透け光）。`EvaluateFabricSheen` は使わない
- 白飛び抑制: `specHeadroom = 1 - saturate(diffuse) * HAIR_SPEC_DIFFUSE_SUPPRESS`
- 合成: `(diffuse + specular * specHeadroom + rim) * Color * Intensity * distAtten * spotAtten`

拡散が明るい部分（光が正面から当たる前髪など）ではハイライトが最大 60% 弱まり、白飛びしにくくなる。

---

## 7. Fabric.hlsli

### `ApplyFabricDetail(uv, lod, worldTangent, mat, inout normal, inout albedo)`

`mat.fabricFreq <= 0` なら何もしない。

1. **接線フレームの構築**: `T = tangent - normal * dot(tangent, normal)` を正規化し、`B = cross(normal, T)`。
   接線が未設定・不正（長さ² が `EPSILON` 未満、NaN）なら、法線 Y が `UP_AXIS_THRESHOLD` 未満では Y 軸、それ以上では X 軸を仮の上方向にして `T = normalize(cross(up, normal))`。
2. **距離フェード**: `weaveFade = saturate(1 - lod / WEAVE_FADE_END_LOD)`。LOD が上がると 0 に近づき、遠景のモアレを防ぐ。
   `weaveUV = uv * fabricFreq * 2π`
3. **法線の揺らし**（織り目の高さ `sin(x)sin(y)` の偏微分）:
   - `du = cos(x) * sin(y) * WEAVE_BUMP_STRENGTH * weaveFade`
   - `dv = sin(x) * cos(y) * WEAVE_BUMP_STRENGTH * weaveFade`
   - `normal = normalize(normal - T*du - B*dv)`
4. **Albedo に織り目を乗せる**: `albedo *= 1 + sin(x) * sin(y) * WEAVE_ALBEDO_AMP * weaveFade`
5. **デライト**（厚塗りテクスチャに描き込まれた影を和らげる）:
   `albedo = lerp(albedo, pow(max(albedo, 1e-4), DELIGHT_GAMMA), DELIGHT_BLEND)`
   ガンマが 1 未満なので暗部ほど持ち上がり、影がわずかにフラットになる。

結果: 布の表面に格子状の細かい陰影が出る。距離が離れると消える。

### `ComputeWrapDiffuse(rawNdotL, wrap)`

`saturate((rawNdotL + wrap) / (1 + wrap))`

`wrap = 0` で通常のランバート。`wrap` が大きいほど、`N·L < 0` の側にも光が回り込み、明暗の境界が柔らかくなる。
`N·L = 1` のとき常に 1 なので、最も明るい部分の明るさは変わらない。

### `ComputeOrenNayarDiffuse(normal, lightDir, viewDir, roughness, wrap)`

粗い面（布、粘土）が逆光側で平坦に見える性質を表す簡易 Oren-Nayar。

```
σ² = roughness²
A  = 1 - 0.50 * σ² / (σ² + 0.33)      // 基本拡散の減衰
B  = 0.45 * σ² / (σ² + 0.09)          // 後方散乱の強さ
cosφ   = 光と視線を接平面へ投影したベクトルの内積（正規化）
α = 法線に近い側（cos が小さい方の角）、β = 遠い側
結果 = A * wrappedNdotL + B * max(0, cosφ) * sinα * (sinβ * NdotL / max(cosβ, 0.05))
```

- `roughness = 0` なら `A = 1, B = 0` となり、ほぼ Wrap Diffuse 単体と同じ。
- `roughness = 1` では `A ≈ 0.62, B ≈ 0.41`。全体がやや暗くなるが、光と視線が同じ側にある領域（正面光）は B 項で明るさが戻る。
- 元の式の `tanβ` は `NdotL / max(cosβ, 0.05)` を使う形に置き換えてあり、輪郭で発散しない。

### `EvaluateFabricSheen(normal, viewDir, albedo, wrappedNdotL, mat)`

直接光による輪郭（斜めから見た面）の起毛光沢。`sheen <= 0` なら 0。

```
lightFactor = lerp(0.25, 1, wrappedNdotL)         // 影側でも 25% 残す
sheenFactor = (1 - NdotV)^4 * sheen * lightFactor
sheenTint   = lerp(sheenColor, albedo + 0.05, 0.5)
結果        = sheenTint * sheenFactor
```

視線に対して面が斜めになるほど（輪郭付近）明るい縁取りになる。色は `sheenColor` と生地色の中間。

### `EvaluateAmbientSheen(normal, viewDir, mat)`

環境光ぶんの弱い輪郭光。`sheenColor * (1 - NdotV)^3 * sheen * 0.35`。
`ClosestHit` では `(Albedo + ambSheen) * g_AmbientColor` の形で使うので、環境光の色で変調される。

---

## 8. Hair.hlsli

### `BuildHairOrthoTangent(normal, worldTangent)`

接線を法線に直交させて正規化する共通ヘルパー。接線が不正なら `ApplyFabricDetail` と同じ上方向のフォールバックを使う。

### `ApplyHairDetail(uv, lod, worldTangent, inout normal, inout albedo)`

毛束の凹凸と縦筋を付ける。つるっとした粘土のような髪を避けるための処理。

1. **LOD フェード**: `lodFade = saturate(1 - lod / HAIR_DETAIL_FADE_LOD)`
2. **頭頂フェード**: 上方向 `upDir = ObjectToWorld * (-HAIR_WORLD_DOWN_DIR)`、`upDot = saturate(dot(normal, upDir))`、
   `crownFade = 1 - smoothstep(CROWN_FADE_START, CROWN_FADE_END, upDot)`。
   真上を向く面ほどディテールを消し、UV の継ぎ目（頭頂のシーム）を目立たなくする。
3. `detailFade = lodFade * crownFade`。0 以下なら終了。
4. **軸の決定**: `HAIR_STRAND_ALONG_V` が true なら `acrossDir = T`、座標 `u = uv.x`。false なら `B` と `uv.y`。
5. **3 周波数の合成**:
   - `p1 = u * FREQ * 2π`（太い毛束）
   - `p2 = u * FREQ * HARMONIC2 * 2π + PHASE2`（中間）
   - `p3 = u * FINE_FREQ * 2π`（細い繊維）
6. **法線**: `slope = Σ cos(pi) * WEIGHTi`、`normal = normalize(normal - acrossDir * slope * BUMP * detailFade)`
7. **Albedo**: `ridge = Σ sin(pi) * WEIGHTi`、`albedo *= 1 + ridge * ALBEDO_AMP * detailFade`

結果: 毛流れに沿った細い縦筋状の陰影とわずかな明暗。遠くと頭頂では消える。

### `ComputeHairStrandDir(normal, worldTangent)`

毛が流れる方向（ワールド空間）を返す。

- `HAIR_USE_WORLD_DOWN = true`: オブジェクトの回転を反映した下方向 `downDir` を法線に直交投影し、`strand = downDir - N * dot(downDir, N)` を正規化する。
  UV の向きに依存せず、頭を一周する均一な横帯のハイライトになる。
  投影後の長さが 0 に近い（法線が真上/真下）ときは `HAIR_POLE_FALLBACK` で再計算し、それでもだめなら `(1,0,0)` を返す（NaN による黒点を防ぐ）。
- `false`: 頂点接線を使う。`HAIR_STRAND_ALONG_V` なら `cross(N, T)`、そうでなければ `T`。

### `ShiftHairTangent(strandDir, normal, shift)`

`normalize(strandDir + normal * shift)`。毛の接線を法線方向へ傾ける（キューティクルの傾き）。
ハイライトの帯が上下に動く。負で上寄り、正で下寄り。

### `ComputeHairShiftJitter(uv)`

毛束ごとにハイライトの位置をずらすノイズ。

```
phase = u * JITTER_FREQ * 2π
wave  = sin(phase) * W1 + sin(phase * HARMONIC2 + PHASE2) * W2
結果  = wave * JITTER_AMP     // 範囲は -AMP ～ +AMP
```

ハイライトの帯がギザギザの毛束状になる。

### `ComputeStrandSpecular(shiftedT, viewDir, lightDir, exponent)`

Kajiya-Kay モデル。

```
H     = normalize(L + V)
sinTH = sqrt(1 - dot(T, H)²)
spec  = max(sinTH, 1e-4) ^ exponent
結果  = smoothstep(0.35, 0.55, spec)
```

髪の接線 T がハーフベクトル H に直交するとき（`sinTH = 1`）最大になる。結果として毛流れに直交する帯が光る（天使の輪）。
最後の `smoothstep(0.35, 0.55, …)` で、弱い裾野を切り落としてくっきりした帯にする（この 0.35 / 0.55 は関数内に直接書かれており、定数ではない）。

### `EvaluateHairSpecular(...)`

2 層のハイライトを合成する。`specularScale <= 0` なら 0。

| 層 | 帯の特徴 | 色 |
| :--- | :--- | :--- |
| 1次（表面反射） | 細く鋭い。一部をセル調のくっきりエッジに置換 | `lerp(albedo, HAIR_SPEC1_COLOR, WHITE_BLEND)` |
| 2次（内部散乱） | 太く広い。シフト値が 1 次と異なるため帯の位置がずれる | `albedo * ALBEDO_BOOST` |

```
t1 = ShiftHairTangent(strand, N, SPEC1_SHIFT + jitter)
raw1 = ComputeStrandSpecular(t1, V, L, SPEC1_EXPONENT)
cel1 = smoothstep(CEL_MIN, CEL_MAX, raw1)
spec1 = lerp(raw1, cel1, SPEC1_CEL_BLEND)
spec2 = ComputeStrandSpecular(t2, V, L, SPEC2_EXPONENT)       // t2 は SPEC2_SHIFT + jitter

lightMask = smoothstep(SPEC_WRAP_MIN, SPEC_WRAP_MAX, rawNdotL)   // 光が当たる面だけ
結果 = (primaryColor * spec1 * SPEC1_SCALE + albedo * BOOST * spec2 * SPEC2_SCALE) * specularScale * lightMask
```

### `EvaluateHairRim(normal, viewDir, lightDir, albedo, wrappedNdotL, mat)`

髪の輪郭の透け光。`sheen <= 0` なら 0。

```
rim        = (1 - NdotV)^RIM_POWER
backLight  = saturate(dot(-V, L) * 0.5 + 0.5)       // 逆光ほど 1
rimWeight  = lerp(BACKLIGHT_MIN, 1, backLight) * lerp(WRAP_MIN, 1, wrappedNdotL)
rimColor   = lerp(albedo * ALBEDO_BOOST, sheenColor, COLOR_BLEND)
結果       = rimColor * rim * rimWeight * sheen * RIM_STRENGTH
```

輪郭が光り、逆光（ライトがカメラの向こう側）で最も強い。順光や影側でも `BACKLIGHT_MIN`、`WRAP_MIN` ぶんは残る。

---

## 9. Fog.hlsli

フォグは 4 種類ある。

| 種類 | 関数 | 適用先 |
| :--- | :--- | :--- |
| 距離フォグ | `ComputeDistanceFogFactor` | ヒット色（`ApplyFog`） |
| 高さフォグ | `ComputeHeightFogFactor` | ヒット色（`ApplyFog`、初期値では無効） |
| 空フォグ | `ApplySkyFog` | 背景色（Miss） |
| ボリュームフォグ | `EvaluateVolumetricLight` | 加算で光芒を足す |

### `ComputeDistanceFogFactor(rayDistance)`

```
d = max(rayDistance - FOG_START_DISTANCE, 0) * FOG_DENSITY
factor = 1 - exp(-d²)
```

開始距離までは 0。それを過ぎると Exp2 カーブで滑らかに立ち上がる。
初期値では距離 1300 で約 63%、約 1680 で上限（`FOG_MAX_OPACITY` = 85%）に達する。

### `ComputeHeightFogFactor(rayDistance, worldPos)`

`FOG_HEIGHT_DENSITY <= 0` なら 0（初期値は無効）。

```
heightAtten = exp(-max(worldPos.y - FOG_HEIGHT_BASE, 0) * FOG_HEIGHT_FALLOFF)
factor = 1 - exp(-max(rayDistance - FOG_START_DISTANCE, 0) * FOG_HEIGHT_DENSITY * heightAtten)
```

床付近ほど濃く、距離が伸びるほど厚くなる。ステージのスモークを表す。

### `ApplyFog(color, rayDistance, worldPos)`

距離と高さを合成する。`fogFactor = 1 - (1 - distFog)(1 - heightFog)`、`min(…, FOG_MAX_OPACITY)` で上限をかけ、`lerp(color, FOG_COLOR, fogFactor)`。

### `ApplySkyFog(skyColor, rayDirection)`

`horizonFactor = 1 - smoothstep(0, FOG_SKY_HEIGHT_MAX, max(rayDirection.y, 0))`、`fogFactor = min(horizonFactor, FOG_MAX_OPACITY)`。
水平以下では最大濃度、仰角が `FOG_SKY_HEIGHT_MAX`（Y 成分）以上ではフォグなし。地平線の近くだけが暗いフォグ色になる。

### ボリュームフォグ（光芒）

| 関数 | 内容 |
| :--- | :--- |
| `ComputeVolFogJitter(pixelPos)` | Interleaved Gradient Noise。`frac(52.98 * frac(dot(pixel, (0.0671, 0.00584))))`。サンプル開始位置をピクセルごとにずらし、少ないステップ数での縞模様を細かいノイズに変える |
| `ComputeHenyeyGreenstein(cosθ, g)` | `(1 - g²) / (4π (1 + g² - 2g cosθ)^1.5)`。`g > 0` は前方散乱（ライトに向かって見ると明るい） |
| `ComputeVolFogPhase(cosθ, g)` | `lerp(HG, 1/(4π), VOLFOG_ISO_BLEND)`。等方性を混ぜて、順光やライトが画面外でも光の柱が見えるようにする |
| `EvaluateVolFogDensity(pos)` | `VOLFOG_HEIGHT_FALLOFF <= 0` なら `VOLFOG_DENSITY` 固定。それ以外は `VOLFOG_DENSITY * exp(-高さ * FALLOFF)` |
| `TraceVolFogShadowRay(...)` | 法線オフセットなしの影レイ（空間中の点用） |
| `EvaluateVolFogSampleLight(pos, rayDir, scene)` | 1 点に届く全スポットライトの散乱光 |
| `EvaluateVolumetricLight(origin, dir, distance, pixel, scene)` | レイマーチング本体 |

`EvaluateVolFogSampleLight` はライトごとに、`Intensity` → `Range` → 円錐外（`OuterCos`）の順に除外し、残った点で影レイを撃つ。
通過すれば `Color * Intensity * distAtten * spotAtten * phase * VOLFOG_SCATTER_STRENGTH` を加算する。
遮蔽物の影になった部分は光芒が途切れ、影の帯になる。

`EvaluateVolumetricLight` のマーチング:

```
marchEnd = min(rayDistance, VOLFOG_MAX_DISTANCE)
marchEnd <= VOLFOG_START_DISTANCE なら 0
stepSize = (marchEnd - START) / STEP_COUNT
各ステップ: t = START + (step + jitter) * stepSize
  density          = EvaluateVolFogDensity(pos)
  scatterAmount    = 1 - exp(-density * stepSize)
  stepTransmittance = exp(-density * EXTINCTION_SCALE * stepSize)
  inScattering    += transmittance * lightInScatter * scatterAmount
  transmittance   *= stepTransmittance
```

結果はフォグ適用後の色に加算する。奥のサンプルほど `transmittance`（手前の霧による減衰）が下がり、寄与が小さくなる。
ステップごとに影レイをライト数だけ撃つので、`VOLFOG_STEP_COUNT` と `SPOT_LIGHT_COUNT` が処理負荷に直結する。

---

## 10. SimpleVS.hlsl / SimplePS.hlsl

レイトレーシングを使わない通常のラスタライズ用の最小シェーダー。

### `vert(VSInput)`（SimpleVS）

```
worldPos = mul(World, float4(pos, 1))
viewPos  = mul(View, worldPos)
projPos  = mul(Proj, viewPos)
```

`SV_Position` に投影後の座標を出力し、頂点色と UV はそのまま渡す。
法線と接線は入力レイアウトに含まれるが使わない。`mul(行列, ベクトル)` の順なので、CPU から渡す行列はこの順序に合わせて転置などを行っておく。

### `pixel(VSOutput)`（SimplePS）

`_MainTex.Sample(smp, uv)` の値をそのまま返す。頂点色は使わない。ライティングも無いので、テクスチャの色がそのまま出る。
