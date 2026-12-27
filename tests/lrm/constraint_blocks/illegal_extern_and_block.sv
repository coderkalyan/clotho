// A class cannot have a constraint block with the name of one of its prototypes.
module t;
  class C;
    rand bit [3:0] x;
    constraint c;
    constraint c { x < 9; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
