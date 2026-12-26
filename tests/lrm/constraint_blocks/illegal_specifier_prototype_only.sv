// A specifier on a prototype is repeated on its external constraint block.
module t;
  class C;
    rand bit [3:0] x;
    extern constraint :initial c;
  endclass

  constraint C::c { x < 9; }

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
