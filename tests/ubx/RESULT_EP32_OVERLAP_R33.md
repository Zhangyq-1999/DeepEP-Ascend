# EP32 Overlap R33 真机结果

## 版本与状态

- 被测公开仓提交 `1e9b16b4e98df662116d1efe022a725ebd1b09f9`
- SHMEM 提交 `b41a8fa560b03ddfd9001052cd6002c6a28de809`
- 运行编号 `ep32-overlap-r33-20261229T132956Z`
- world size 32，H4096，E640，TopK8，BF16，Shared Smooth INT8 Dispatch
- 状态 `failed`

## 首个失败

BS1 在 Combine 正确性阶段 `combine.check.0` 失败，32 个 rank 都出现误差。误差统计如下：

- 每个 rank 不匹配元素数为 3852 至 4096，张量长度为 4096
- 允许的绝对误差为 0.03125
- rank 0 最大绝对误差为 2.296875，位置为 `(0, 34)`
- rank 1 最大绝对误差为 3.125，位置为 `(0, 64)`
- rank 31 最大绝对误差为 10.5625，位置为 `(0, 1)`

进程退出码为 1。BS32 和 BS512 没有继续执行，因此本轮没有有效性能结论。

## 证据

结果目录包含以下脱敏证据：

- `failure_summary.json`
- `failure_excerpt.txt`
- `environment.json`
- `cases.json`
- `progress_all.tar.gz`

## 构建记录

- EP16 UDMA 补丁 SHA256 `2ceea051d1b777512c7633a8613466336d6cf019f5ebc85aec59856dcaefa289`
- 安装的 `libshmem.so` SHA256 `dc8f7a473c6e947093d9e2293f77c0f2bbc9fec37df27389319db1ad8267422f`
- 安装的 DeepEP C 扩展 SHA256 `8d5fdc4ad7bf1912b917a92642fb7e67526da9fbeb07412ce4a22775806e2b0e`
- 安装的 DeepEP device kernel SHA256 `56660d0f72ff2881c569dfb7fc1c31b404bbd6166864eee046720847cb25f9a1`

本结果只记录 R33 的精度失败，不把失败运行写成性能结果。

