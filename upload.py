import os
import hashlib
import json
import paramiko

# --- 配置部分 ---
CONFIG = {
    "host": "47.104.253.112",
    "port": 22,
    "username": "root",
    # 私钥路径,放入项目根目录
    "private_key_path": "ali_server_key.pem",
    "remote_dir": "/opt/1panel/apps/openresty/openresty/www/sites/ESP-OTA/index/ESPPWM/OTA",
    "base_url": "http://47.104.253.112/ESPPWM/OTA",
    "firmware_path": ".pio/build/esp32s3devkitc/firmware.bin", # 请确保环境名(esp32s3devkitc)正确
    "fs_path": ".pio/build/esp32s3devkitc/littlefs.bin"
}

def get_md5(file_path):
    """计算文件的 MD5 值"""
    hash_md5 = hashlib.md5()
    with open(file_path, "rb") as f:
        for chunk in iter(lambda: f.read(4096), b""):
            hash_md5.update(chunk)
    return hash_md5.hexdigest().upper()

def upload_and_update():
    # 1. 检查本地文件是否存在
    if not os.path.exists(CONFIG["firmware_path"]) or not os.path.exists(CONFIG["fs_path"]):
        print(f"❌ 找不到固件文件，请先在 PlatformIO 中执行 Build。")
        return

    # 2. 获取用户输入
    version_str = input("请输入新版本号 (当前版本 2.0.1, 建议输入例如 2.0.2): ")

    # 3. 计算 MD5
    print("正在计算固件 MD5...")
    fw_md5 = get_md5(CONFIG["firmware_path"])
    fs_md5 = get_md5(CONFIG["fs_path"])

    # 4. 生成新的 version.json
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
    print(f"✅ 已生成 version.json (MD5: {fw_md5[:8]}...)")

    # 5. 使用私钥上传到服务器
    print(f"正在通过私钥连接到 {CONFIG['host']}...")
    try:
        # 加载私钥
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
        print(f"\n🚀 部署成功！ESP32 现在可以检测到版本 {version_str} 了。")
        
    except Exception as e:
        print(f"\n❌ 连接或上传失败: {e}")
        print("请确认 CONFIG 中的 private_key_path 是否正确。")

if __name__ == "__main__":
    upload_and_update()