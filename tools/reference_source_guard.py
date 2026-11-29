"""Conservative project-local Python import closure and source-stability guard.

Reads source, never imports/evaluates it. Flat tools imports only; unaccounted
dynamic/relative/package loading fails closed. Standard-library files are outside
this project-source inventory. This is consistency checking, not a file lock.
"""
import ast
import hashlib
from pathlib import Path

ROOTS=('tools/prepare_native_delay.py',)
SCHEMA=1

def read_source(path):
    return Path(path).read_bytes()

def capture(repo,roots=ROOTS):
    repo=Path(repo).resolve();pending=[repo/n for n in roots];sources={}
    while pending:
        path=pending.pop().resolve()
        try:name=path.relative_to(repo).as_posix()
        except ValueError:raise ValueError('reference source escapes repository')
        if name in sources:continue
        if path.suffix!='.py' or not path.is_file():raise ValueError('reference Python source missing')
        data=read_source(path);tree=ast.parse(data,filename=name)
        sources[name]=hashlib.sha256(data).hexdigest()
        for node in ast.walk(tree):
            if isinstance(node,ast.Call):
                function=node.func
                if (isinstance(function,ast.Name) and function.id in ('__import__','exec','eval')) or (
                    isinstance(function,ast.Attribute) and function.attr in ('import_module','exec_module','spec_from_file_location')):
                    raise ValueError('dynamic reference loading requires explicit provenance support')
            if isinstance(node,ast.Import):modules=[a.name for a in node.names]
            elif isinstance(node,ast.ImportFrom):
                if node.level:raise ValueError('relative reference import requires explicit provenance support')
                modules=[node.module] if node.module else []
            else:continue
            for module in modules:
                if module.split('.')[0] in ('importlib','runpy'):raise ValueError('dynamic reference loader import unsupported')
                for base in (repo/'tools',repo):
                    parts=module.split('.')
                    if len(parts)>1 and ((base/parts[0]).exists() or (base/parts[0]).with_suffix('.py').is_file()):
                        raise ValueError('package reference import requires explicit provenance support')
                    local=base/Path(*parts)
                    if local.is_dir():raise ValueError('package reference import requires explicit provenance support')
                    candidate=local.with_suffix('.py')
                    if candidate.is_file():pending.append(candidate);break
    return {'schema':SCHEMA,'roots':list(roots),'sources':dict(sorted(sources.items()))}

def verify_snapshot(repo,snapshot):
    if not isinstance(snapshot,dict) or type(snapshot.get('schema')) is not int or snapshot.get('schema')!=SCHEMA or snapshot.get('roots')!=list(ROOTS):
        raise ValueError('unsupported reference-source provenance')
    current=capture(repo)
    if current!=snapshot:raise ValueError('reference source or import closure changed')
    return current

def verify_record(repo,record):
    provenance=record.get('reference_provenance')
    if not isinstance(provenance,dict) or type(provenance.get('schema')) is not int or provenance!={'schema':SCHEMA,'roots':list(ROOTS)}:
        raise ValueError('legacy or incomplete reference-source provenance; historical identity not inferred')
    return verify_snapshot(repo,dict(provenance,sources=record.get('reference_sources')))

def provenance(snapshot):
    return {'schema':snapshot['schema'],'roots':snapshot['roots']}
