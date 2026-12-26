// A uniqueness constraint cannot be soft: only an expression or a dist can.
module t;
  class C;
    rand bit [3:0] x, y;
    constraint c { soft unique {x, y}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
