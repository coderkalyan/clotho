// 10.8: a connection to an input port is an assignment-like context, so an
// assignment pattern and an unpacked array concatenation can be connected to an
// array port, and are continuous.
module child(input var int p[0:1]);
endmodule

module top;
  int x, y;
  child pattern('{x, y});
  child concat({y, x});

  initial begin
    x = 5;
    y = 6;
    #1 $display("pattern %0d %0d", pattern.p[0], pattern.p[1]);
    $display("concat %0d %0d", concat.p[0], concat.p[1]);
    y = 60;
    #1 $display("pattern %0d %0d", pattern.p[0], pattern.p[1]);
    $display("concat %0d %0d", concat.p[0], concat.p[1]);
  end
endmodule
