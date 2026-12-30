// 9.2.2.2: a variable that always_comb writes through a stream target cannot be written by another process.
module top;
  logic [15:0] v = 16'h1234;
  logic [7:0] x, y;
  always_comb {>>{x, y}} = v; initial x = 8'h00;
endmodule
