// dist is not applied to a randc variable.
module t;
  class C;
    randc bit [1:0] x;
    constraint c { x dist {0 := 1, 1 := 3}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
