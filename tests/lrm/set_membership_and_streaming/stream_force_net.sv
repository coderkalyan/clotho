// Ruling on A.8.5 with 10.6.2: a net can be forced, but not through a stream, which is only a variable_lvalue.
module top;
  wire [7:0] w;
  initial force {>>{w}} = 8'h11;
endmodule
