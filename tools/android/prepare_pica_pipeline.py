"""Prepare guarded build copies of the pinned portable PICA compiler.

Strip OoT-derived shader catalogs from this diagnostic path. Live PICA bytecode
uses the upstream decompiler; neither the upstream checkout nor game files change.
"""
import hashlib
from pathlib import Path
import sys


def replace_once(source, old, new):
    if source.count(old) != 1:
        raise ValueError('Pinned PICA adaptation site changed')
    return source.replace(old, new)


def prepare(upstream, destination):
    destination.mkdir(parents=True, exist_ok=True)
    inventory = {
        'tools/oot3d/native_pica_frontend/oot3d_native_pica_shader_gen.cpp':
            '13a626d974caa96b149a0db992173d302cfbc49d8ecf2724a44d87a99e1c730b',
        'tools/oot3d/native_game_runtime/oot3d_native_pica_vulkan_bridge.cpp':
            '5e7c917c6d5a2fb012ff32c9b32b33fbd065f1237e908bd15f46fce712921e94',
        'tools/oot3d/third_party/azahar_pica/video_core/shader/generator/glsl_shader_decompiler.cpp':
            '602625920cbfa196bf4a5d49d8aae7e69f138e4efb57754e4cfacbf25d61e278',
    }
    for relative, digest in inventory.items():
        raw = (upstream / relative).read_bytes()
        # The pinned Linux checkout has LF; tolerate the local Windows mirror.
        raw = raw.replace(b'\r\n', b'\n')
        if hashlib.sha256(raw).hexdigest() != digest:
            raise ValueError(f'Pinned PICA source changed: {relative}')
        source = raw.decode('utf-8')
        if relative.endswith('oot3d_native_pica_shader_gen.cpp'):
            source = replace_once(source, '#include "oot3d_translated_vertex_programs.h"',
                '#include "fast/renderer3ds/pica_vertex_program.h"\n#include <array>\n'
                'namespace Oot3dNativeGame {\n'
                'inline const std::array<Fast::Renderer3ds::PicaTranslatedVertexProgram, 0> kTranslatedVertexPrograms{};\n}\n')
        elif relative.endswith('oot3d_native_pica_vulkan_bridge.cpp'):
            source = replace_once(source, '#include "oot3d_native_vertex_binaries.h"', '')
            source = replace_once(source, '#include "oot3d_static_shadow_actor_catalog.h"', '')
            source = replace_once(source,
                'return additionalOnly ? AdditionalTitleVertexArtifacts() : TitleVertexArtifacts();',
                '(void)additionalOnly; return {};')
            source = replace_once(source, 'return TitlePassArtifacts();', 'return {};')
            source = replace_once(source, 'draw.VertexArtifacts = TitleVertexArtifacts();', 'draw.VertexArtifacts = {};')
            source = replace_once(source, '''Oot3dNativeGame::StaticShadowCacheEligibleActor(
            overrides != nullptr && overrides->StaticShadowActors != nullptr
                ? *overrides->StaticShadowActors
                : Oot3dNativeGame::Oot3dStaticShadowActorPolicy(),
            plan.Composition.NativeActorGeometry,
            plan.Composition.NativeActorIdentity)''', 'false /* Title-specific shadow policy is not installed in this diagnostic. */')
        else:
            source = replace_once(source, '#include <spdlog/fmt/fmt.h>', '#include <fmt/format.h>')
        output = destination / Path(relative).name
        if not output.exists() or output.read_text(encoding='utf-8') != source:
            output.write_text(source, encoding='utf-8', newline='\n')


if __name__ == '__main__':
    prepare(Path(sys.argv[1]), Path(sys.argv[2]))
