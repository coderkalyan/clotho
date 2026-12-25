// Every string literal argument is a format string, not only the first one.
module top;
  logic [7:0] a = 8'd10;
  logic [7:0] b = 8'd11;
  initial $display("a=%0d", a, " b=%h", b, " c=%b.", 2'b10);
endmodule
