// 24.3 (Syntax 24-1), 23.5: an extern program declaration gives the ports of a
// program that is defined later with (.*).
extern program p(input logic [3:0] a);

module top;
  p u(4'd6);
endmodule

program p(.*);
  initial #1 $display("a=%0d", a);
endprogram
