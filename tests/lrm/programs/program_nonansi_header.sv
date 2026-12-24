// 24.3 (Syntax 24-1): a program may declare its ports in the body.
module top;
  wire [3:0] y;
  p u(4'd6, y);
endmodule

program p(a, y);
  input [3:0] a;
  output [3:0] y;
  assign y = a + 4'd1;
  initial #1 $display("a=%0d y=%0d", a, top.y);
endprogram
