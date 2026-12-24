// 8.7: a property initializer reads the members of the object being built, not
// those of the object whose method builds it.
class Base;
  int k = 3;
endclass

class C extends Base;
  int a = f();
  int b = k + 1;
  function int f();
    return k + 4;
  endfunction
endclass

class Maker;
  int k = 100;
  C made;
  function void make();
    made = new;
    k = k + 1;
  endfunction
endclass

module top;
  C c;
  Maker m;
  initial begin
    c = new;
    $display("built in the module %0d %0d", c.a, c.b);
    m = new;
    m.make();
    $display("built in a method %0d %0d", m.made.a, m.made.b);
    $display("builder %0d", m.k);
  end
endmodule
