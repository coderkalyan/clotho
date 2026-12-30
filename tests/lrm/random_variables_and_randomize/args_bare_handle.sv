// A randomize() call without a receiver is made on `this`, also where its first argument
// is a class handle (18.11).
class O;
  int n;
endclass

class C;
  rand O h;
  rand bit [31:0] x;
  int pre;
  function void pre_randomize();
    pre++;
  endfunction
  function void f();
    void'(randomize(h, x));
  endfunction
endclass

module top;
  C c = new;
  initial begin
    c.h = new;
    c.f();
    $display("%0d %b", c.pre, c.x != 0);
    c.h = null;
    c.f();
    $display("%0d", c.pre);
  end
endmodule
