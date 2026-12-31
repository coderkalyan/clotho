// soft is followed by an expression, so it cannot apply to an implication of a constraint set.
module t;
  class C;
    rand bit m;
    rand bit [3:0] x;
    constraint c { soft m -> { x == 3; } }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
