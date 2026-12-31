// An x bit in a bound of a range is an error: the call fails and x keeps its value. The range is not
// treated as empty, which would give 0 (18.5.3, 18.3, 18.6.3).
module t;
  class C;
    rand bit [1:0] x;
    logic [1:0] hi;
    constraint c { x dist {0 := 1, [1:hi] := 1}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 3;
    c.hi = 2'b1x;
    ret = c.randomize();
    $display("x bit: returned %0d x=%0d", ret, c.x);
    c.hi = 2'b10;
    ret = c.randomize();
    $display("known: returned %0d", ret);
  end
endmodule
