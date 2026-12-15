import hashlib
import pathlib
import re
import subprocess
import sys
import tempfile

prefix = pathlib.Path.home() / '.platformio/packages/toolchain-xtensa-esp-elf/bin/xtensa-esp32-elf-'

def run(tool, *args):
    return subprocess.check_output([str(prefix) + tool, *map(str, args)], text=True, timeout=10)

chain = (
    ('workerTaskEntry', r'::workerTaskEntry\(void\*\)$'),
    ('stepWorker', r'::NetworkWorkerBridge::stepWorker\('),
    ('backendBlynkConnect', r'::backendBlynkConnect\('),
    ('BlynkProtocol::run', r'BlynkProtocol.*(?:3runEb\$constprop\$0|::run\(bool\))$'),
    ('_connectToPort', r'::_connectToPort\(unsigned short\)$'),
    ('NetworkClientSecure::connect(host, port)', r'^NetworkClientSecure::connect\(char const\*, unsigned short\)$'),
    ('NetworkClientSecure::connect(host, port, CA, cert, key)', r'^NetworkClientSecure::connect\(char const\*, unsigned short, char const\*, char const\*, char const\*\)$'),
    ('NetworkClientSecure::connect(IPAddress, port, host, CA, cert, key)', r'^NetworkClientSecure::connect\(IPAddress, unsigned short, char const\*, char const\*, char const\*, char const\*\)$'),
    ('start_ssl_client', r'^start_ssl_client\('),
    ('mbedtls_x509_crt_parse', r'^mbedtls_x509_crt_parse$'),
    ('mbedtls_x509_crt_parse_der', r'^mbedtls_x509_crt_parse_der$'),
    ('mbedtls_x509_crt_parse_der_internal', r'^mbedtls_x509_crt_parse_der_internal$'),
    ('mbedtls_x509_get_name', r'^mbedtls_x509_get_name$'),
)
if '--peer' in sys.argv:
    sys.argv.remove('--peer')
    chain = chain[:8] + (
        ('ssl_starttls_handshake', r'^ssl_starttls_handshake\('),
        ('mbedtls_ssl_handshake', r'^mbedtls_ssl_handshake$'),
        ('mbedtls_ssl_handshake_step', r'^mbedtls_ssl_handshake_step$'),
        ('mbedtls_ssl_handshake_client_step', r'^mbedtls_ssl_handshake_client_step$'),
        ('mbedtls_ssl_parse_certificate', r'^mbedtls_ssl_parse_certificate$'),
    ) + chain[10:]
    expected_bound = 2208
else:
    expected_bound = 1696
if '--historical' in sys.argv:
    sys.argv.remove('--historical')
    expected_stack_size = 1536
else:
    expected_stack_size = 6144
indirect_edges = (('stepWorker', 'backendBlynkConnect'), ('_connectToPort', 'NetworkClientSecure::connect(host, port)'))
for elf in map(pathlib.Path, sys.argv[1:]):
    body = elf.read_bytes()
    sections = run('objdump','-h',elf)
    text = re.search(r'^\s*\d+\s+\.flash\.text\s+([0-9a-f]+)\s+([0-9a-f]+)\s+[0-9a-f]+\s+([0-9a-f]+)', sections, re.M)
    blob_size, blob_vma, blob_off = (int(field, 16) for field in text.groups())
    names = {}
    symbols = run('nm','-S','-C','--defined-only',elf)
    for entry in re.finditer(r'^([0-9a-f]+) ([0-9a-f]+) [tT] (.+)$', symbols, re.M):
        address, size = (int(entry[field],16) for field in (1, 2))
        names[entry[3]] = (address, size)
    members = [(key, *next(value for name, value in names.items() if re.search(pattern, name))) for key, pattern in chain]
    reserve = re.search(r'^([0-9a-f]+) ([0-9a-f]+) [bB] .*::gWorkerStack$', symbols, re.M)
    stack_address, stack_bytes = (int(field, 16) for field in reserve.groups())
    assert stack_bytes == expected_stack_size
    if expected_stack_size == 6144:
        assert stack_address % 16 == 0
    print(f'ELF {elf.parent.name}: {hashlib.sha256(body).hexdigest()}')
    print(f'  .flash.text off={blob_off:#x} VMA={blob_vma:#x} size={blob_size:#x}; stack={stack_bytes} at {stack_address:#x}')
    frames = []
    with tempfile.TemporaryDirectory() as directory:
        section_file = pathlib.Path(directory) / 'flash-text.bin'
        section_file.write_bytes(body[blob_off:blob_off+blob_size])
        for index, (label, address, size) in enumerate(members):
            listing = run('objdump','-D','-b','binary','-m','xtensa',f'--adjust-vma={blob_vma:#x}',
                          f'--start-address={address:#x}',f'--stop-address={address+size:#x}',section_file)
            frame = re.search(rf'^\s*{address:x}:\s+[a-f0-9]+\s+entry\s+a1,\s+(0x[0-9a-f]+|\d+)', listing, re.M)
            assert frame, label
            frames.append(int(frame[1],0))
            edge = 'leaf of measured chain'
            if index + 1 < len(members):
                next_label, next_address, _ = members[index + 1]
                if (label,next_label) in indirect_edges:
                    assert re.search(r'\bcallx8\b', listing)
                    edge = 'source-resolved callback/vtable'
                else:
                    call = re.search(rf'^\s*([0-9a-f]+):\s+[a-f0-9]+\s+call8\s+{next_address:#x}(?:\s|$)', listing, re.M)
                    assert call, f'{label} → {next_label}'
                    edge = f'call8 at 0x{call[1]}'
            print(f'  {address:#x} {frames[-1]:4} B  {label} ({edge})')
    print(f'  total fixed frame lower bound={sum(frames)} B; remainder over this path bound={stack_bytes-sum(frames)} B')
    assert sum(frames) == expected_bound
