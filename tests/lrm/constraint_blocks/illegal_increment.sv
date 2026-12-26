// Operators with side effects are not allowed in constraints.
module t;
  class C;
    rand bit [3:0] x;
    int n;
    constraint c { x == (n++); }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
