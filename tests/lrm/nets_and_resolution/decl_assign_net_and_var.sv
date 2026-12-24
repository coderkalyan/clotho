// 6.5: an assignment in a net declaration is continuous, one in a variable declaration only
// initializes.
module top;
  bit a, b;
  wire w = a & b;
  logic v = a & b;
  initial begin
    #1 a = 1'b1;
    b = 1'b1;
    #1 $display("%b %b", w, v);
  end
endmodule
