// 11.3.6, 11.6.1: the inner right-hand side is sized by its own 8-bit target, not by the outer one.
module top;
  logic [15:0] w;
  logic [7:0] a, b, c;
  initial begin
    a = 8'hff;
    b = 8'h01;
    w = (c = (a + b) >> 1);
    $display("w=%h c=%h", w, c);
  end
endmodule
