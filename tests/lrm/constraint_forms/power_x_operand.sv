// An x in a state operand makes the whole result x, which is illegal in a constraint and
// equals no value. It does not count as an exponent of 0 (11.4.3, 18.3).
module t;
  class C;
    rand int y;
    integer e;
    constraint p { y == 2 ** e; }
  endclass

  C c;

  initial begin
    c = new;
    c.e = 'x;
    $display("returned %0d", c.randomize());
  end
endmodule
