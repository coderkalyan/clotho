// 11.5.2: the declared bounds determine the element an address names. The
// leftmost element is the one at the first bound.
module t;
  logic [7:0] down [7:4]  = '{8'd1, 8'd2, 8'd3, 8'd4};
  logic [7:0] up   [4:7]  = '{8'd1, 8'd2, 8'd3, 8'd4};
  logic [7:0] neg  [-1:1] = '{8'd1, 8'd2, 8'd3};
  int         i;
  initial begin
    i = 4;
    $display("down[4] %0d", down[i]);
    $display("up[4] %0d", up[i]);
    i = -1;
    $display("neg[-1] %0d", neg[i]);
  end
endmodule
