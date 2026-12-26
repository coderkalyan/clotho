// 4-state operators are illegal in constraints.
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x === 3; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
