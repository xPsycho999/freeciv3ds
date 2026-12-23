import os
import subprocess
import sys

def main():
    script_dir = os.path.dirname(os.path.abspath(__file__))
    project_root = os.path.dirname(script_dir)
    
    src_dir = os.path.join(project_root, "freeciv", "data", "stdsounds")
    music_src_dir = os.path.join(project_root, "freeciv", "data", "stdmusic")
    dest_dir = os.path.join(project_root, "3ds_port", "romfs", "data", "stdsounds")
    
    if not os.path.exists(src_dir):
        print(f"Error: Source directory {src_dir} does not exist.")
        sys.exit(1)
        
    os.makedirs(dest_dir, exist_ok=True)
    
    # Get all .ogg files in stdsounds
    ogg_files = [f for f in os.listdir(src_dir) if f.endswith(".ogg")]
    
    # Also grab the main music track from stdmusic
    if os.path.exists(music_src_dir):
        music_files = [f for f in os.listdir(music_src_dir) if f.endswith(".ogg")]
        for mf in music_files:
            # We copy/convert music too
            ogg_files.append(os.path.join("..", "stdmusic", mf))
            
    print(f"Found {len(ogg_files)} audio files to convert.")
    
    for f in ogg_files:
        if f.startswith(".." + os.sep):
            # This is music
            in_path = os.path.abspath(os.path.join(src_dir, f))
            out_name = os.path.basename(f).replace(".ogg", ".wav")
        else:
            in_path = os.path.join(src_dir, f)
            out_name = f.replace(".ogg", ".wav")
            
        out_path = os.path.join(dest_dir, out_name)
        
        print(f"Converting {os.path.basename(in_path)} -> {out_name}...")
        
        # Convert to: PCM 16-bit signed, mono, 22050 Hz
        cmd = [
            "ffmpeg", "-y",
            "-i", in_path,
            "-acodec", "pcm_s16le",
            "-ac", "1",
            "-ar", "22050",
            out_path
        ]
        
        try:
            subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        except subprocess.CalledProcessError as e:
            print(f"Error converting {f}: {e}")
            sys.exit(1)
            
    print("Audio conversion completed successfully!")

if __name__ == "__main__":
    main()
