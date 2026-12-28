// A bare `s` in a method of A names the block that the object has under that name (LRM 18.5.2, as for
// a virtual method). Called on a D object, the method turns off D's static block s, not A's; A's
// block stays on for A objects. Only D's block is in force for D, so its randomize() draws x == 2.
class A;
  rand bit [3:0] x;
  static constraint s { x == 1; }
  task t();
    s.constraint_mode(0);
  endtask
endclass
class D extends A;
  static constraint s { x == 2; }
endclass

module top;
  A a;
  D d;
  initial begin
    a = new;
    d = new;
    d.t();
    $display("%0d %0d", a.s.constraint_mode(), d.s.constraint_mode());
    $finish;
  end
endmodule
