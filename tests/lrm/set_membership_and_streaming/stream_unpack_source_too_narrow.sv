// Ruling on 11.4.14.3 with 10.7: the targets do not widen the sum, which gives 8 of the 9 bits they need.
module top;
  logic c;
  logic [7:0] s;
  logic [7:0] a = 8'hFF;
  logic [7:0] b = 8'h01;
  initial {>>{c, s}} = a + b;
endmodule
