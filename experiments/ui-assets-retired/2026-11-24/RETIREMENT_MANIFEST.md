# UI 素材隔离记录 — 2026-11-24

以下素材已从正式源码素材目录移至本隔离目录。文件内容未重编码；SHA-256 与隔离后文件一致。隔离用于防止后续生产 QML 继续误用，并保留回溯，不代表公开许可。

| 原路径 | 隔离路径 | 尺寸/格式 | SHA-256 | 原因 |
|---|---|---|---|---|
| `src/qtquick/assets/cat-cutout.png` | `src/qtquick/assets/cat-cutout.png` | 159×123 PNG RGBA | `d72e96f22207e062bc7d591ed84fcef2f616dcc851c5bb96d8364d627c4ec5fe` | 首页引用的错误暗色猫图；最大 Alpha 仅 0.117647，无法代表批准图中的白猫。由批准图猫区域生成了单独的透明衍生素材替代。 |
| `src/qtquick/assets/hero/main-scene-v4-recreated.png` | `src/qtquick/assets/hero/main-scene-v4-recreated.png` | 1672×941 PNG RGB | `f2eada5f14807bba3d705ce7ae064424352af9fc5ca6132e5f5389ed7b7ccf94` | 未被当前生产源码引用的完整重构场景图；不能代替唯一批准首页。 |
| `src/qtquick/assets/hero/main-scene-v5-redrawn.png` | `src/qtquick/assets/hero/main-scene-v5-redrawn.png` | 1536×1024 PNG RGBA | `1818ce7f047ae05b58428f1fae5afee37d2ed6777b73c878e8611e2e24c1def2` | 未被当前生产源码引用的旧版卡通重绘场景，风格与批准首页冲突。 |
| `src/qtquick/assets/catalog/app_icon_catalog_claude.png` | `src/qtquick/assets/catalog/app_icon_catalog_claude.png` | 28×31 PNG RGBA | `ba3d54c22266997a4c45b6a89248db278267135892f5f34862a14fef40a5530a` | 未被生产 QML 引用；与素材包低分辨率错位裁片 SHA 相同，不能作为独立完整 Claude 图标。 |
| `src/qtquick/assets/catalog/app_icon_catalog_cursor.png` | `src/qtquick/assets/catalog/app_icon_catalog_cursor.png` | 27×30 PNG RGBA | `0893d5f607c65481a07cb32b829443e2647836006114b7d11c97988b23dcf262` | 未被生产 QML 引用；与素材包低分辨率错位裁片 SHA 相同。 |
| `src/qtquick/assets/catalog/app_icon_catalog_git.png` | `src/qtquick/assets/catalog/app_icon_catalog_git.png` | 31×38 PNG RGBA | `800abb012ad1b33dd3ae2b1eae47f980607d9093c064928150a886fe86539c25` | 未被生产 QML 引用；与素材包截图裁片 SHA 相同且尺寸/边界不适合作为统一目录图标。 |
| `src/qtquick/assets/catalog/app_icon_catalog_node.png` | `src/qtquick/assets/catalog/app_icon_catalog_node.png` | 31×36 PNG RGBA | `df78c8da76f09bda2a83bad3f01f69ee6320ffd2f9fe74f27dd3e93b7d072c27` | 未被生产 QML 引用；与素材包低分辨率错位裁片 SHA 相同。 |
| `src/qtquick/assets/catalog/app_icon_catalog_python.png` | `src/qtquick/assets/catalog/app_icon_catalog_python.png` | 33×36 PNG RGBA | `23e905ed9130cec21c47dbbf956bbce6f715f94c20b1f50b7ade8fff7e3c905b` | 未被生产 QML 引用；与素材包低分辨率截图裁片 SHA 相同。 |

批准首页原图没有移动或修改。原路径均为移动前的路径；映射后的实际文件位于本目录对应层级。
