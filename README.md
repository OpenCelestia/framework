<p align="right"><a href="README.en.md">English</a> | <b>中文</b></p>

# Celestia · framework

Celestia 中间件框架层，向上支撑 [`application`](https://github.com/OpenCelestia/application)，向下封装 [`hardware`](https://github.com/OpenCelestia/hardware) 与 [`core`](https://github.com/OpenCelestia/core)。

## 模块

| 目录 | 说明 |
|------|------|
| `runtime/` | 运行时框架与模块加载 |
| `gateway/` | 进程/服务间通信网关 |
| `services/` | 框架级公共服务 |
| `ui/` | UI 框架与渲染支撑 |
| `tests/` | 测试 |

## 构建

由顶层 `repo` 工程统一构建，使用工程根目录的 `build.sh`。

## 许可

以 **Apache License 2.0** 授权，详见 [LICENSE](LICENSE) 与 [NOTICE](NOTICE)。所引用的第三方开源库位于独立的 `third_party` 仓库，各自保留其原始许可。

## 贡献

见 [CONTRIBUTING.md](CONTRIBUTING.md)（采用 DCO，提交需 `-s` 签名）。
