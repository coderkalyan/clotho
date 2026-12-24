// 18.7: a name in an unrestricted inline block is looked up first in the class
// of the object, then from the scope of the call: here an argument, then a
// property of the calling class.
class C1;
  rand int x;
  int lim = 5;
endclass

class C2;
  int x = 1000;
  int lim = 100;
  int y = 2;
  task doit(C1 f, int x, int z);
    int ok;
    ok = f.randomize() with { x == lim + y + z; };
    $display("ok=%0d f.x=%0d this.x=%0d x=%0d", ok, f.x, this.x, x);
  endtask
endclass

module top;
  C1 f = new;
  C2 caller = new;

  initial caller.doit(f, 2000, 30);
endmodule
