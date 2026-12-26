// A prototype has at most one external constraint block.
module t;
  class C;
    rand bit [3:0] x;
    constraint c;
  endclass

  constraint C::c { x < 9; }
  constraint C::c { x > 2; }

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
