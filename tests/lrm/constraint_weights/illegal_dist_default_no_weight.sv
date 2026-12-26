// default needs a weight.
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x dist {1 := 3, default}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
