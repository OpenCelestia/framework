<p align="right"><b>English</b> | <a href="README.md">中文</a></p>

# Celestia · framework

Middleware. It serves [`application`](https://github.com/OpenCelestia/application) and calls [`hardware`](https://github.com/OpenCelestia/hardware) and [`core`](https://github.com/OpenCelestia/core).

## Modules

| Directory | Role |
|-----------|------|
| `runtime/` | Runtime and module loading |
| `gateway/` | Inter-service gateway |
| `services/` | Shared framework services |
| `ui/` | UI framework and rendering support |
| `tests/` | Tests |

## Build

Build from the repo workspace root with `build.sh`.

## License

Apache License 2.0. See [LICENSE](LICENSE) and [NOTICE](NOTICE). Third-party libraries live in the separate `third_party` repository and keep their own licenses.

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). Commits use the DCO (`git commit -s`).
