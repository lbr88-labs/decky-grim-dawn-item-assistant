import copy
import unittest
from tests.test_integration_service import Harness, GAME, SESSION, snapshot
from tests.test_policy import item
from backend.integration_protocol import ProtocolError, canonical
from backend.integration_service import IntegrationService

class Pages(Harness):
    def __init__(self):
        super().__init__();self.pages=[];self.change=None
        cap=next(cap for cap in self.manifest['capabilities'] if cap['id']=='inventory')
        cap.update(available=True,reason='',verbs=['snapshot','subscribe'])
        base=snapshot();base['domain']='inventory'
        for page in range(16):
            value=copy.deepcopy(base);values=[]
            for number in range(page*16+1,page*16+17):
                descriptor=item(number)
                for field in ('record','prefix','suffix','component','augment'):descriptor[field]='"'*256
                descriptor.update(stats=[],skillModifiers=[],complete=False);values.append(descriptor)
            value['data']={'items':values};self.pages.append({'pageIndex':page,'pageCount':16,'snapshot':value})
    def exchange(self,request):
        if request['verb'] not in ('snapshot','resync'):return super().exchange(request)
        self.calls.append(copy.deepcopy(request));page=request.get('pageIndex',0)
        if page:self.assert_token=request['snapshotId']==self.pages[0]['snapshot']['snapshotId']
        result=copy.deepcopy(self.pages[page])
        if self.change and page==1:self.change(result)
        return {'protocol':2,'requestId':request['requestId'],'ok':True,'result':result}

class InventoryPageTests(unittest.TestCase):
    def service(self,pages):
        service=IntegrationService(pages,{GAME},{'fixture-hook'},clock=lambda:1000);service.connect();return service
    def test_256_worst_native_descriptors_reassemble_only_after_all_bounded_pages(self):
        pages=Pages();service=self.service(pages)
        for page in pages.pages:self.assertLessEqual(len(canonical(page)),65536)
        result=service.snapshot('inventory')
        self.assertEqual(len(result['data']['items']),256)
        self.assertEqual(len({value['itemId'] for value in result['data']['items']}),256)
        self.assertEqual(service.cached('inventory'),result)
        self.assertEqual([call.get('pageIndex',0) for call in pages.calls if call['verb']=='snapshot'],list(range(16)))
        self.assertTrue(pages.assert_token)
    def test_missing_duplicate_reordered_and_changed_identity_pages_require_resync(self):
        changes=[lambda page:page.update(pageIndex=0),lambda page:page.update(pageIndex=2),
            lambda page:page.update(pageCount=15),lambda page:page['snapshot'].update(generation=2),
            lambda page:page['snapshot'].update(characterId=None),
            lambda page:page['snapshot'].update(snapshotId='11111111-1111-1111-1111-111111111111'),
            lambda page:page['snapshot']['data']['items'].pop(),
            lambda page:page['snapshot']['data']['items'][0].update(itemId=pages.pages[0]['snapshot']['data']['items'][0]['itemId'])]
        for change in changes:
            with self.subTest(change=change):
                pages=Pages();service=self.service(pages);service.snapshot('inventory');pages.change=change
                with self.assertRaises(ProtocolError):service.snapshot('inventory')
                with self.assertRaises(ProtocolError) as error:service.cached('inventory')
                self.assertEqual(error.exception.code,'resync_required')

    def test_initial_and_continuation_compatibility_failures_invalidate_the_entire_session(self):
        for code in ('session_mismatch','unsupported_build','schema_mismatch','protocol_mismatch'):
            for failure_page in (0,1):
                with self.subTest(code=code,page=failure_page):
                    pages=Pages();original=pages.exchange
                    def exchange(request):
                        if request.get('domain')=='context':return Harness.exchange(pages,request)
                        if request.get('domain')=='inventory' and request.get('pageIndex',0)==failure_page:
                            return {'protocol':2,'requestId':request['requestId'],'ok':False,'error':{'code':code}}
                        return original(request)
                    pages.exchange=exchange;service=self.service(pages)
                    service.snapshot('context');service.subscribe('context',250)
                    with self.assertRaises(ProtocolError) as error:service.snapshot('inventory')
                    self.assertEqual(error.exception.code,code)
                    self.assertIsNone(service.manifest);self.assertEqual(service.subscriptions,{})
                    for domain in ('context','inventory'):
                        with self.assertRaises(ProtocolError) as error:service.cached(domain)
                        self.assertEqual(error.exception.code,'not_ready')

    def test_recoverable_page_failures_preserve_other_domain_state(self):
        for code in ('resync_required','not_ready','timeout'):
            with self.subTest(code=code):
                pages=Pages();original=pages.exchange
                def exchange(request):
                    if request.get('domain')=='context':return Harness.exchange(pages,request)
                    if request.get('pageIndex')==1:return {'protocol':2,'requestId':request['requestId'],'ok':False,'error':{'code':code}}
                    return original(request)
                pages.exchange=exchange;service=self.service(pages)
                context=service.snapshot('context');subscription=service.subscribe('context',250)
                with self.assertRaises(ProtocolError):service.snapshot('inventory')
                self.assertEqual(service.cached('context'),context)
                self.assertEqual(service.subscriptions,{subscription:'context'})
                with self.assertRaises(ProtocolError) as error:service.cached('inventory')
                self.assertEqual(error.exception.code,'resync_required')
