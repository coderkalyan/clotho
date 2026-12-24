// 11.8.3: extension follows the sign of the right-hand side alone; the
// unsignedness of a concatenation target does not matter.
module t;
  logic signed [1:0] s = 2'b10;
  logic        [3:0] hi, lo;
  initial begin
    {hi, lo} = s;
    $display("%b %b", hi, lo);
  end
endmodule
