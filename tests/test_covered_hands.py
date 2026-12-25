import json
from pathlib import Path
import tempfile
import unittest
from check_external_dynamics import check


class CoveredHands(unittest.TestCase):
    def test_source_required_and_limbs_still_mandatory(self):
        body = dict(b=[], w=[], i=[], v=[])
        active = {}
        for side, target, sign in [('L','Left',-1), ('R','Right',1)]:
            def add(name, parent, offset):
                body['b'].append([name, parent, [[1,0,0,-offset*sign],[0,1,0,0],[0,0,1,0],[0,0,0,1]]])
            add('Wrist_'+side,'',.5)
            for digit in ('Thumb','Index','Middle','Ring','Pinky'):
                for i in (1,2,3):
                    add(f'{digit}_{i:02}_{side}','',.5+i*.04)
            parent = 'Elbow_'+side
            for i in (1,2):
                name = f'Sleeve_{side}_{i}'
                add(name,parent,.5+i*.14)
                parent = name
                body['w'].append([1])
                body['i'].append([len(body['b'])-1])
                body['v'].append([sign*(.5+i*.14),0,0])
            active.update({target+n:100 for n in ('Hand','Arm','ForeArm','Leg','Foot','UpLeg')})
        pose = dict(profile='UMA', corners=120, bad=0, weightError=0, armSeam=[0],
                    skirtAxis=[0,0,0], regions={}, active=active)
        frames = [[pose],[pose]]
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp)/'parts.json'
            path.write_text(json.dumps({'M_Body':body}))
            with self.assertRaisesRegex(ValueError,'lost limb'):
                check(frames)
            self.assertIn('handCoverage',check(frames,path)[0])
            active['RightHand']=0
            with self.assertRaisesRegex(ValueError,'lost limb'):
                check(frames,path)
            active['RightHand']=100
            body['i'][0]=[1]
            path.write_text(json.dumps({'M_Body':body}))
            with self.assertRaisesRegex(ValueError,'lost limb'):
                check(frames,path)
