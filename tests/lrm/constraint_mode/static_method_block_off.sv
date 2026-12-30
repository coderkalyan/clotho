// A static method has no object, so it names a static block by its name alone (LRM 18.9). That
// block's mode is one for every object (LRM 18.5.10): turning it off in a static method turns it off
// for all of them.
class A;
  rand bit [3:0] x;
  static constraint s { x == 1; }
  static function void off();
    s.constraint_mode(0);
  endfunction
endclass

module top;
  A a;
  int ok;
  initial begin
    a = new;
    A::off();
    ok = a.randomize();
    $display("%0d %0d %0d", ok, a.s.constraint_mode(), A::s.constraint_mode());
    $finish;
  end
endmodule
