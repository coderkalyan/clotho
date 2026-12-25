// Constraint block names are unique within a class.
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x < 9; }
    constraint c { x > 2; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
