// Ruling on 10.6.2: a part-select of a variable cannot be forced, inside a stream target either.
module top;
  logic [7:0] a;
  initial force {>>{a[3:0]}} = 4'h1;
endmodule
