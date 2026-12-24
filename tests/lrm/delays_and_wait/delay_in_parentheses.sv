// 9.4: a delay in parentheses is one expression of any form: a number, a unary
// operation, a based literal or an element of an array. Each delay is 5.
`timescale 1ns/1ns
module top;
  int d [2] = '{3, 5};
  initial begin
    #(5) $display("number %0d", $time);
    #(+5) $display("unary %0d", $time);
    #(8'd5) $display("based literal %0d", $time);
    #(d[1]) $display("select %0d", $time);
  end
endmodule
