// An item of a dist is an integral or real expression or a range. Unlike in inside, it cannot be an
// unpacked array.
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] values[2] = '{1, 2};
    constraint c { x dist {values := 1, 3 := 2}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
