"""Explicit four-file historical data policy; no game analysis or execution."""
import argparse
import hashlib
import json
from pathlib import Path
from reference_source_guard import capture

PROFILE='ivalice-exmem-scheduler-bindings-v1'
PUBLISHED_COMMIT='9b165cf06fdcf632ae46c84fd368cfd197a202c2'
REVIEW='01a1a2f4-cda8-7773-bc56-9124b9b4a432'
ARCHIVE_DIRECTORY='historical-public-sources'
# Independently pinned exact public versions, corroborated against publication,
# preserved public bytes and retained original identities. Never input-derived.
PINS={
 'runtime/ivalice_native_schedule.c':('46e08f7be82314c7c0c6ee74ca7376591b1d9ea230e65d00ebddb8289f38f757','88a5519fcec618fd5e157b91c8c018514821d44f128f595a0a7d5e29e2595d24'),
 'runtime/ivalice_native_schedule.h':('1d61597dd1b682bdd46e9e0ae4f230008a7401b1a9044477b46398d84f0546ba','13041593404e9477fd2234253e4e9d448d507d7e7dcc8e6a146ba2cefae83436'),
 'runtime/ivalice_native_segment.c':('63592e4d93bc2a02bb3c234325e653e5f9921c84ff5211224ee79da924c266d3','a59d831f8bb9fa6b5b08e581ec9399c5e1acbc737cb48bb98c16f2804856822b'),
 'runtime/ivalice_native_segment.h':('725f23cbebb4c685f821e04fbcc53b67d56757bc089f9adc7bcce5b129f508a8','31caa2173946cf9b111b79608fd53fb69e3da32a6445307db3ba716feb8b4059')}

def document():
    return {'schema':1,'profile':PROFILE,'published_commit':PUBLISHED_COMMIT,'current_review':REVIEW,
            'archive_directory':ARCHIVE_DIRECTORY,
            'mappings':{n:{'old_sha256':a,'current_sha256':b,'archive':n} for n,(a,b) in PINS.items()}}

def validate_document(value):
    if not isinstance(value,dict) or type(value.get('schema')) is not int or value!=document():
        raise ValueError('four-source binding policy/schema/names/pins differ')

def strict_path(path):
    """Reject links/junctions/alternate resolved paths, including in-scope ones."""
    p=Path(path).absolute()
    try:resolved=p.resolve()
    except (OSError,RuntimeError) as e:raise ValueError('source-binding path cannot resolve') from e
    if p!=resolved:raise ValueError('source-binding link or noncanonical path forbidden')
    return p

def emit(private_root,out):
    repo=Path(__file__).resolve().parents[1];root=strict_path(private_root);destination=strict_path(out)
    try:destination.relative_to(root)
    except ValueError:raise ValueError('binding output escapes private scope')
    try:destination.relative_to(repo)
    except ValueError:pass
    else:raise ValueError('binding output enters repository')
    if destination==root or destination.exists():raise ValueError('fresh private binding directory required')
    roots=('tools/exmem_source_bindings.py',);sources=capture(repo,roots);observed={};blobs={}
    for n,(old,current) in PINS.items():
        for path,expected in ((repo/n,current),(repo/'tests/fixtures/exmem-source-bindings-v1'/(n+'.txt'),old)):
            p=strict_path(path)
            try:p.relative_to(repo)
            except ValueError:raise ValueError('public binding source escapes repository')
            raw=p.read_bytes()
            if hashlib.sha256(raw).hexdigest()!=expected:raise ValueError('public binding source identity differs')
            observed[p]=(expected,raw)
            if expected==old:blobs[n]=raw
    if capture(repo,roots)!=sources:raise ValueError('binding helper source changed')
    for p,(h,_) in observed.items():
        if hashlib.sha256(p.read_bytes()).hexdigest()!=h:raise ValueError('binding source replaced')
    destination.mkdir(parents=True)
    for n,raw in blobs.items():
        p=destination/ARCHIVE_DIRECTORY/n;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(raw)
    raw=(json.dumps(document(),indent=2)+'\n').encode();name=destination/'historical-source-bindings-private.json';name.write_bytes(raw)
    for p,(h,_) in observed.items():
        if hashlib.sha256(p.read_bytes()).hexdigest()!=h:raise ValueError('binding source replaced')
    if capture(repo,roots)!=sources:raise ValueError('binding helper source changed')
    print(json.dumps({'profile':PROFILE,'binding_sha256':hashlib.sha256(raw).hexdigest(),'mappings':4,'original_execution':False}))
    return name

if __name__=='__main__':
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--private-root',type=Path,required=True);p.add_argument('--out',type=Path,required=True)
    a=p.parse_args();emit(a.private_root,a.out)
