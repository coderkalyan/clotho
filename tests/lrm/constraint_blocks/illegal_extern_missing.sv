// A prototype of the explicit form needs an external constraint block.
module t;
  class C;
    rand bit [3:0] x;
    extern constraint c;
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
