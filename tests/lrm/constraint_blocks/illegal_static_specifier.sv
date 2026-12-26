// A static constraint has no override specifiers.
module t;
  class C;
    rand bit [3:0] x;
    static constraint :initial c { x < 9; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
