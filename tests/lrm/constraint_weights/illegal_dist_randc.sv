// The expression of a dist cannot be a randc variable.
module t;
  class C;
    randc bit [3:0] x;
    constraint c { x dist {1 := 1, 2 := 2}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
