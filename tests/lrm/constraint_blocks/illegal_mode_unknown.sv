// constraint_mode() needs a constraint block that exists in the class hierarchy.
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x < 9; }
  endclass

  C c;
  initial begin
    c = new;
    c.x.constraint_mode(0);
    $display("%0d", c.randomize());
  end
endmodule
