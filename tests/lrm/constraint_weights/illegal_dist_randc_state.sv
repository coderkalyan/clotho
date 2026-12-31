// The expression of a dist contains a rand variable. A randc variable does not count, also if the
// expression is not that variable alone.
module t;
  class C;
    randc bit [3:0] x;
    bit [3:0] s;
    constraint c { x + s dist {1 := 1, 2 := 2}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
