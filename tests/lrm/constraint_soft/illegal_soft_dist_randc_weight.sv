// A soft constraint cannot refer to a randc variable, not even in a weight of a soft dist.
module t;
  class C;
    rand bit x;
    randc bit [1:0] y;
    constraint c { soft x dist {0 := y, 1 := 1}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
