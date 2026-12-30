// 6.5: a variable in the stream target of a continuous assignment cannot be assigned by a procedure as well.
module top;
  logic [15:0] v = 16'h1234;
  logic [7:0] x, y;
  assign {>>{x, y}} = v; initial x = 8'h00;
endmodule
