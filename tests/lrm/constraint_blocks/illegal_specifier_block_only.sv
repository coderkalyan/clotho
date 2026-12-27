// A specifier on an external constraint block is also on its prototype.
module t;
  class C;
    rand bit [3:0] x;
    extern constraint c;
  endclass

  constraint :final C::c { x < 9; }

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
