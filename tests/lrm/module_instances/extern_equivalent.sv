// 23.5: the port types of an extern declaration and of the module shall be equivalent
// (6.22.2). They need not match, so the ranges can differ.
extern module sub(input logic [7:0] a, input logic b); module sub(input logic [0:7] a, input logic b);
  initial #1 $display("a=%h b=%b", a, b);
endmodule

module top;
  sub u(8'hA1, 1'b1);
endmodule
