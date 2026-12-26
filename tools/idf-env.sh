# 用法：source tools/idf-env.sh
# 激活本项目声明的 ESP-IDF 6.0.2。EIM 的激活脚本只把 idf.py 设成 shell 别名，
# codecraft 找不到，所以这里把它放进 PATH。
_activate="${IDF_ACTIVATE_SCRIPT:-$HOME/.espressif/tools/activate_idf_v6.0.2.sh}"
if [ ! -f "$_activate" ]; then
  echo "没有找到 $_activate，请先安装 ESP-IDF 6.0.2，或设置 IDF_ACTIVATE_SCRIPT" >&2
  unset _activate
  return 1
fi
. "$_activate" >/dev/null
export PATH="$IDF_PYTHON_ENV_PATH/bin:$IDF_PATH/tools:$PATH"
unset _activate
idf.py --version
