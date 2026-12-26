// The arguments of an object's randomize() are its properties, not variables of the caller.
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c;
  bit [15:0] v;
  initial begin
    c = new;
    $display("%0d", c.randomize(v) with { v == 5; });
  end
endmodule
