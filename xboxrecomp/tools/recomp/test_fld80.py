import unittest
from .disasm import Instruction, Operand
from .lifter import Lifter


class Fld80Test(unittest.TestCase):
    """fld / fstp tbyte ptr: 80-bit reals are converted, not read as floats."""

    def lift(self, mnemonic):
        instruction = Instruction(0, 6, mnemonic, 'xword ptr [0x77469a]', '')
        instruction.operands = [Operand(type='mem', mem_disp=0x77469a, mem_size=10)]
        return '\n'.join(Lifter().lift_instruction(instruction))

    def test_load(self):
        result = self.lift('fld')
        self.assertIn('fp_push(recomp_fld80(MEM80_PTR(', result)
        self.assertNotIn('MEMF', result)

    def test_store_pops(self):
        result = self.lift('fstp')
        self.assertIn('recomp_fstp80(MEM80_PTR(', result)
        self.assertIn('fp_pop()', result)


if __name__ == '__main__':
    unittest.main()
