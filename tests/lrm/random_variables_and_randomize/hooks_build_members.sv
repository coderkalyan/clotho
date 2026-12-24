// 18.6.2: pre_randomize() runs before the object is randomized, so an array
// sized there and an object created there are randomized in the same call.
class Child;
  rand bit [7:0] v;
  constraint k { v == 9; }
endclass

class Parent;
  rand bit [7:0] d [];
  rand Child c;
  constraint kd { foreach (d[i]) d[i] == i + 1; }
  function void pre_randomize();
    d = new [3];
    c = new;
  endfunction
endclass

module top;
  Parent p = new;
  int ok;

  initial begin
    ok = p.randomize();
    $display("ok=%0d", ok);
    $display("array: size=%0d", p.d.size());
    foreach (p.d[i]) $display("  d[%0d]=%0d", i, p.d[i]);
    $display("object: v=%0d", p.c.v);
  end
endmodule
