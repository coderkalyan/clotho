// With state operands, 0 to a negative power is x for every solution, so that there is none
// (Table 11-4, 18.3).
module t;
  class C;
    rand int y;
    int b, e;
    constraint p { y == b ** e; }
  endclass

  C c;

  initial begin
    c = new;
    c.b = 0;
    c.e = -1;
    $display("returned %0d", c.randomize());
  end
endmodule
