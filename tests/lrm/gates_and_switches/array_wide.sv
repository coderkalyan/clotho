// 28.3.5, 28.3.6: an array can be longer than a machine word, with several terminals split.
module top;
  logic [99:0] a = '0, b = '0;
  wire [99:0] y;
  xor g [99:0] (y, a, b);
  initial begin
    a[0] = 1'b1;
    b[64] = 1'b1;
    a[99] = 1'b1;
    #1 $display("%h", y);
  end
endmodule
