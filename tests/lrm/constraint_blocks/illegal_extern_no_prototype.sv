// An external constraint block needs a prototype in the class.
module t;
  class C;
    rand bit [3:0] x;
  endclass

  constraint C::c { x < 9; }

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
