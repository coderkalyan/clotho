// The expression of a dist contains a rand variable. One in a weight does not count.
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] v;
    constraint c { v dist {0 := 1, 1 := x}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
