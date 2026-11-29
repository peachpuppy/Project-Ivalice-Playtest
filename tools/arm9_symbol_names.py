"""Project-owned deterministic address naming; original mappings stay private."""
import hashlib
import re
import struct


def naming_record(address,words,name,confidence,evidence,previous=None):
    if address%4 or not words or not re.fullmatch(r'[A-Za-z_][A-Za-z_0-9]*',name):
        raise ValueError('invalid symbol identity')
    if confidence not in ('observed_behavior','candidate','unknown') or not evidence:
        raise ValueError('name requires explicit confidence and evidence')
    fingerprint=hashlib.sha256(struct.pack('<{}I'.format(len(words)),*words)).hexdigest()
    record={'schema_version':1,'module':'main_arm9','address':address,'runtime_address':address,'mode':'arm','name':name,
            'size':len(words)*4,'sha256':fingerprint,'confidence':confidence,'evidence':evidence,
            'responsibility':'unknown','responsibility_evidence':[],'aliases':[]}
    if previous:
        for key in ('module','address','mode','name','size','sha256'):
            if previous[key]!=record[key]:raise ValueError('existing mapping changed; explicit review required')
        record['aliases']=previous.get('aliases',[])
        record['responsibility']=previous.get('responsibility','unknown')
        record['responsibility_evidence']=previous.get('responsibility_evidence',[])
    return record


def block_name(record,address):
    if address%4 or not record['address']<=address<record['address']+record['size']:
        raise ValueError('block outside named region')
    return '{}_block_{:04x}'.format(record['name'],address-record['address'])
