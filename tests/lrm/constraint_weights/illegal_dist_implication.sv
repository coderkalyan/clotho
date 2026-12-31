// A dist cannot be the condition of an implication constraint.
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c { x dist {1 := 1, 2 := 2} -> y == 0; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
