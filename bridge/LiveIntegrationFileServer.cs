using System.Runtime.InteropServices;
using System.Runtime.Versioning;
using System.Text;
using Microsoft.Win32.SafeHandles;

namespace IAGrim.UI.Controller {
    /// <summary>Bounded local read-only relay. Runs off the UI and game threads.</summary>
    internal sealed class LiveIntegrationFileServer:IDisposable {
        private readonly string _root;
        private readonly LiveIntegrationRelay _relay;
        private readonly CancellationTokenSource _stop=new();
        private Task? _task;
        public LiveIntegrationFileServer(string root,Func<byte[],byte[]>? exchange=null){
            _root=Path.GetFullPath(root);
            foreach(string directory in new[]{_root,Path.Combine(_root,"requests"),Path.Combine(_root,"responses"),
                Path.Combine(_root,"native"),Path.Combine(_root,"native","requests"),Path.Combine(_root,"native","responses"),Path.Combine(_root,"modules")})LivePrivateFiles.Directory(directory);
            _relay=new LiveIntegrationRelay(exchange??Exchange);
        }
        public void Start(){if(_task!=null)throw new InvalidOperationException("Relay already started");
            _task=Task.Run(async()=>{while(!_stop.IsCancellationRequested){
                try{PollOnce(DateTimeOffset.UtcNow.ToUnixTimeMilliseconds());}catch(IOException){}catch(UnauthorizedAccessException){}
                try{await Task.Delay(10,_stop.Token);}catch(OperationCanceledException){break;}
            }});
        }
        public int PollOnce(long now){
            RequireDirectories();
            int processed=0;
            foreach(var path in System.IO.Directory.EnumerateFiles(Path.Combine(_root,"requests"),"*.json").Take(4)){
                var id=Path.GetFileNameWithoutExtension(path);
                if(!Guid.TryParseExact(id,"D",out var guid)||guid==Guid.Empty||guid.ToString("D")!=id)continue;
                string claimed=path+".processing";
                try{LivePrivateFiles.Plain(path);File.Move(path,claimed);}catch(IOException){continue;}
                try{
                    byte[] raw=LivePrivateFiles.Read(claimed,65536);
                    string response=_relay.Handle(new UTF8Encoding(false,true).GetString(raw),now);
                    // Filename and JSON identity must agree; mismatched requests get no response.
                    using var request=System.Text.Json.JsonDocument.Parse(raw,new System.Text.Json.JsonDocumentOptions{MaxDepth=16});
                    if(request.RootElement.GetProperty("requestId").GetString()!=id)continue;
                    LivePrivateFiles.WriteAtomic(Path.Combine(_root,"responses",id+".json"),Encoding.UTF8.GetBytes(response));processed++;
                }catch(Exception error) when(error is IOException||error is UnauthorizedAccessException||error is System.Text.Json.JsonException||error is KeyNotFoundException||error is DecoderFallbackException||error is InvalidOperationException){}
                finally{File.Delete(claimed);}
            }
            return processed;
        }
        private byte[] Exchange(byte[] packet){
            RequireDirectories();
            string id=Encoding.ASCII.GetString(packet,32,36);
            var request=Path.Combine(_root,"native","requests",id+".bin");var response=Path.Combine(_root,"native","responses",id+".json");
            try{
                LivePrivateFiles.WriteAtomic(request,packet);
                var timer=System.Diagnostics.Stopwatch.StartNew();
                while(timer.ElapsedMilliseconds<1500&&!_stop.IsCancellationRequested){
                    if(File.Exists(response))return LivePrivateFiles.Read(response,65536);
                    Thread.Sleep(10);
                }throw new TimeoutException();
            }finally{File.Delete(request);File.Delete(response);}
        }
        public void Dispose(){_stop.Cancel();_task?.Wait(TimeSpan.FromSeconds(2));_stop.Dispose();}
        private void RequireDirectories(){
            foreach(string directory in new[]{_root,Path.Combine(_root,"requests"),Path.Combine(_root,"responses"),
                Path.Combine(_root,"native"),Path.Combine(_root,"native","requests"),Path.Combine(_root,"native","responses"),Path.Combine(_root,"modules")})LivePrivateFiles.RequireDirectory(directory);
        }
    }

    internal static class LivePrivateFiles {
        private const UnixFileMode DirectoryMode=UnixFileMode.UserRead|UnixFileMode.UserWrite|UnixFileMode.UserExecute;
        private const UnixFileMode FileMode=UnixFileMode.UserRead|UnixFileMode.UserWrite;
        [StructLayout(LayoutKind.Sequential)]private struct SecurityAttributes{public int Length;public IntPtr Descriptor;[MarshalAs(UnmanagedType.Bool)]public bool Inherit;}
        [DllImport("advapi32.dll",CharSet=CharSet.Unicode,SetLastError=true)]private static extern bool ConvertStringSecurityDescriptorToSecurityDescriptor(string text,uint revision,out IntPtr descriptor,out uint size);
        [DllImport("kernel32.dll")]private static extern IntPtr LocalFree(IntPtr value);
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]private static extern bool CreateDirectory(string path,ref SecurityAttributes attributes);
        [DllImport("kernel32.dll",CharSet=CharSet.Unicode,SetLastError=true)]private static extern SafeFileHandle CreateFile(string path,uint access,uint share,ref SecurityAttributes attributes,uint creation,uint flags,IntPtr template);
        [DllImport("libc",SetLastError=true)]private static extern int open(string path,int flags);
        [SupportedOSPlatform("windows")]
        private static SecurityAttributes Private(out IntPtr descriptor){
            if(!ConvertStringSecurityDescriptorToSecurityDescriptor(LiveWindowsSecurity.CreationSddl(),1,out descriptor,out _))throw new IOException("Private ACL unavailable");
            return new SecurityAttributes{Length=Marshal.SizeOf<SecurityAttributes>(),Descriptor=descriptor,Inherit=false};
        }
        internal static void Plain(string path){
            var current=Path.GetFullPath(path);
            while(!string.IsNullOrEmpty(current)){
                if((File.GetAttributes(current)&FileAttributes.ReparsePoint)!=0)throw new IOException("Reparse point rejected");
                current=Path.GetDirectoryName(current);
            }
        }
        internal static void Directory(string path){
            var parent=Path.GetDirectoryName(path);if(parent!=null)Plain(parent);
            if(!System.IO.Directory.Exists(path)){
                if(OperatingSystem.IsWindows()){var attributes=Private(out var descriptor);try{
                    if(!CreateDirectory(path,ref attributes)&&Marshal.GetLastPInvokeError()!=183)throw new IOException("Private directory unavailable");
                }finally{LocalFree(descriptor);}}
                else System.IO.Directory.CreateDirectory(path,DirectoryMode);
            }
            RequireDirectory(path);
        }
        internal static void RequireDirectory(string path){
            Plain(path);
            if(OperatingSystem.IsWindows()){
                var attributes=Private(out var descriptor);SafeFileHandle handle;
                try{handle=CreateFile(path,0x00020080,7,ref attributes,3,0x02200000,IntPtr.Zero);}finally{LocalFree(descriptor);}
                using(handle)LiveWindowsSecurity.Require(handle,true);
            }else if((File.GetAttributes(path)&FileAttributes.Directory)==0||(File.GetUnixFileMode(path)&(UnixFileMode)0x3f)!=0)throw new IOException("Directory is not private");
        }
        internal static byte[] Read(string path,int maximum){
            Plain(path);RequireDirectory(Path.GetDirectoryName(path)!);SafeFileHandle handle;
            if(OperatingSystem.IsWindows()){
                var attributes=Private(out var descriptor);try{handle=CreateFile(path,0x80000000,0,ref attributes,3,0x00200000,IntPtr.Zero);}finally{LocalFree(descriptor);}
            }else{
                if((File.GetUnixFileMode(path)&(UnixFileMode)0x3f)!=0)throw new IOException("File is not private");
                int descriptor=open(path,0x20000|0x800);if(descriptor<0)throw new IOException("Cannot open private file");handle=new SafeFileHandle((IntPtr)descriptor,true);
            }
            using(handle)using(var stream=new FileStream(handle,FileAccess.Read)){
                if(OperatingSystem.IsWindows())LiveWindowsSecurity.Require(handle,false);
                if(!stream.CanSeek||stream.Length<=0||stream.Length>maximum)throw new IOException("Invalid file bounds/type");
                var result=new byte[(int)stream.Length];stream.ReadExactly(result);if(stream.ReadByte()!=-1)throw new IOException("File grew");return result;
            }
        }
        internal static void WriteAtomic(string path,byte[] bytes){
            if(bytes.Length==0||bytes.Length>65536)throw new IOException("Payload bound");
            var parent=Path.GetDirectoryName(path)!;RequireDirectory(parent);string temporary=path+"."+Guid.NewGuid().ToString("N")+".tmp";
            try{
                if(OperatingSystem.IsWindows()){
                    var attributes=Private(out var descriptor);SafeFileHandle handle;
                    try{handle=CreateFile(temporary,0x40020080,0,ref attributes,1,0x80,IntPtr.Zero);}finally{LocalFree(descriptor);}
                    using(handle)using(var stream=new FileStream(handle,FileAccess.Write)){LiveWindowsSecurity.Require(handle,false);stream.Write(bytes);stream.Flush(true);}
                }else{
                    using var stream=new FileStream(temporary,new FileStreamOptions{Mode=System.IO.FileMode.CreateNew,Access=FileAccess.Write,Share=FileShare.None,UnixCreateMode=FileMode});
                    stream.Write(bytes);stream.Flush(true);
                }
                File.Move(temporary,path,false);
            }finally{File.Delete(temporary);}
        }
    }
}
