// An inline block is a constraint block, so an operator with a side effect is not allowed in
// it, also on a variable of the caller.
module t;
  class C;
    rand bit [15:0] x;
  endclass

  C c;
  int n = 3;
  initial begin
    c = new;
    $display("%0d", c.randomize() with { x == n++; });
  end
endmodule
