// An x bit in a single item is an error: the call fails and x keeps its value. The bit does not match
// both values, as it does for inside in a procedure (18.5.3, 18.3, 18.6.3).
module t;
  class C;
    rand bit [1:0] x;
    logic [1:0] v;
    constraint c { x dist {v := 1}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 0;
    c.v = 2'b1x;
    ret = c.randomize();
    $display("x bit: returned %0d x=%0d", ret, c.x);
    c.v = 2'b10;
    ret = c.randomize();
    $display("known: returned %0d x=%0d", ret, c.x);
  end
endmodule
