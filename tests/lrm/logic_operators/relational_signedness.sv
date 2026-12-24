// 11.4.4: the comparison is signed, with sign extension, only if both operands
// are signed; otherwise it is unsigned, with zero extension.
module t;
  logic signed [3:0] minus1 = -4'sd1;
  logic        [3:0] u1 = 4'd1;
  logic signed [7:0] s5 = 8'sd5;
  logic        [7:0] u20 = 8'd20;
  initial begin
    $display("signed -1 < unsigned 1: %b", minus1 < u1);
    $display("signed -1 < wider signed 5: %b", minus1 < s5);
    $display("signed -1 < wider unsigned 20: %b", minus1 < u20);
  end
endmodule
