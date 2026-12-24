// 6.6, 6.7.1 b): in an array of nets, everything that no driver reaches is z, whether it is
// selected by a constant or by a variable, read directly or copied to another net.
module drv(output wire [3:0] o);
  assign o = 4'b0110;
endmodule

module top;
  int i = 1;
  wire [3:0] w [2][2];
  wire [3:0] d [5:4];
  drv u (w[0][1]);
  assign w[1][0][1:0] = 2'b01;
  assign d[4] = 4'b1001;
  wire [3:0] c = w[0][0];
  initial begin
    #1;
    $display("driven by a port %b", w[0][1]);
    $display("driven in some bits %b", w[1][0]);
    $display("undriven %b", w[0][0]);
    $display("undriven, variable index %b", w[i][i]);
    $display("undriven, copied %b", c);
    $display("descending range %b %b", d[5], d[4]);
  end
endmodule
