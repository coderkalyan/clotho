// An x or z bit in a weight is an error: the call fails and x keeps its value. A later call with a
// known weight succeeds (18.5.3, 18.3, 18.5.12, 18.6.3).
module t;
  class C;
    rand bit x;
    logic [3:0] w;
    constraint c { x dist {0 := w, 1 := 1}; }
  endclass

  C c;
  int ret;

  initial begin
    c = new;
    c.x = 0;
    c.w = 4'b0x01;
    ret = c.randomize();
    $display("x bit: returned %0d x=%0d", ret, c.x);
    c.w = 4'b01z0;
    ret = c.randomize();
    $display("z bit: returned %0d x=%0d", ret, c.x);
    c.w = 4'b0100;
    ret = c.randomize();
    $display("known: returned %0d", ret);
  end
endmodule
