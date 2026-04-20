import os
import hashlib
import json
import paramiko
import subprocess
import sys
import re

# --- 配置部分 ---
CONFIG = {
    "host": "47.104.253.112",
    "port": 22,
    "username": "root",
    "private_key_path": "ali_server_key.pem", # 放在工程根目录
    "remote_dir": "/opt/1panel/apps/openresty/openresty/www/sites/ESP-OTA/index/ESPPWM/OTA",
    "base_url": "http://47.104.253.112/ESPPWM/OTA",
    "env_name": "esp32s3devkitc",
    "header_path": "src/Definitions.h", # 版本号定义的头文件路径
    "firmware_path": ".pio/build/esp32s3devkitc/firmware.bin",
    "fs_path": ".pio/build/esp32s3devkitc/littlefs.bin"
}

def get_version_from_header(header_path):
    """从 Definitions.h 中正则表达式匹配版本号"""
    if not os.path.exists(header_path):
        return None
    try:
        with open(header_path, "r", encoding="utf-8") as f:
            content = f.read()
            # 匹配 const String FIRMWARE_VERSION = "x.x.x";
            match = re.search(r'FIRMWARE_VERSION\s*=\s*"([^"]+)"', content)
            if match:
                return match.group(1)
    except Exception as e:
        print(f"读取头文件版本出错: {e}")
    return None

def get_pio_path():
    """自动定位 Windows 下的 pio.exe 绝对路径"""
    home_dir = os.path.expanduser("~")
    # 默认 PlatformIO Core 安装路径
    pio_path = os.path.join(home_dir, ".platformio", "penv", "Scripts", "pio.exe")
    if not os.path.exists(pio_path):
        # 如果找不到，尝试从系统 PATH 环境寻找
        return "pio" 
    return pio_path

def run_pio_build():
    """执行编译任务"""
    pio_cmd = get_pio_path()
    print(f"🛠️  正在开始 PlatformIO 编译任务 (使用: {pio_cmd})")
    
    # 1. 编译 App 固件
    print(f"👉 正在编译固件 (环境: {CONFIG['env_name']})...")
    fw_result = subprocess.run([pio_cmd, "run", "-e", CONFIG["env_name"]], shell=True)
    if fw_result.returncode != 0:
        print("❌ 固件编译失败。")
        sys.exit(1)

    # 2. 编译 LittleFS 镜像
    print("\n👉 正在生成 LittleFS 镜像...")
    fs_result = subprocess.run([pio_cmd, "run", "-t", "buildfs", "-e", CONFIG["env_name"]], shell=True)
    if fs_result.returncode != 0:
        print("❌ LittleFS 镜像生成失败。")
        sys.exit(1)
    
    print("✅ 编译任务全部完成！\n")

def get_md5(file_path):
    """计算文件的 MD5 值"""
    hash_md5 = hashlib.md5()
    with open(file_path, "rb") as f:
        for chunk in iter(lambda: f.read(4096), b""):
            hash_md5.update(chunk)
    return hash_md5.hexdigest().upper()

def upload_and_update():
    # 1. 编译前置任务
    run_pio_build()

    # 2. 自动获取版本号
    version_str = get_version_from_header(CONFIG["header_path"])
    if version_str:
        print(f"✨ 自动识别到版本号: {version_str}")
    else:
        version_str = input("⚠️  无法自动识别版本，请手动输入: ")

    # 3. 检查编译输出
    if not os.path.exists(CONFIG["firmware_path"]) or not os.path.exists(CONFIG["fs_path"]):
        print(f"❌ 错误：编译输出文件不存在，请检查路径。")
        return

    # 4. 计算 MD5 并生成 JSON
    print("正在计算 MD5 校验值...")
    fw_md5 = get_md5(CONFIG["firmware_path"])
    fs_md5 = get_md5(CONFIG["fs_path"])

    version_data = {
        "version": version_str,
        "items": [
            {
                "type": "fs",
                "url": f"{CONFIG['base_url']}/littlefs.bin",
                "md5": fs_md5
            },
            {
                "type": "firmware",
                "url": f"{CONFIG['base_url']}/firmware.bin",
                "md5": fw_md5
            }
        ]
    }
    
    with open("version.json", "w") as f:
        json.dump(version_data, f, indent=2)

    # 5. 使用 .pem 私钥上传
    print(f"正在通过私钥连接到 {CONFIG['host']}...")
    try:
        # 加载私钥文件
        my_key = paramiko.RSAKey.from_private_key_file(CONFIG["private_key_path"])
        
        transport = paramiko.Transport((CONFIG["host"], CONFIG["port"]))
        transport.connect(username=CONFIG["username"], pkey=my_key)
        sftp = paramiko.SFTPClient.from_transport(transport)

        files_to_upload = {
            CONFIG["firmware_path"]: "firmware.bin",
            CONFIG["fs_path"]: "littlefs.bin",
            "version.json": "version.json"
        }

        for local_p, remote_n in files_to_upload.items():
            remote_p = os.path.join(CONFIG["remote_dir"], remote_n).replace("\\", "/")
            print(f"正在上传: {remote_n} -> {remote_p}")
            sftp.put(local_p, remote_p)

        sftp.close()
        transport.close()
        print(f"\n🚀 一键部署成功！")
        print(f"固件版本: {version_str}")
        print(f"OTA 地址: {CONFIG['base_url']}/version.json")
        
    except Exception as e:
        print(f"\n❌ 连接或上传失败: {e}")

if __name__ == "__main__":
    upload_and_update()