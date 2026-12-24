// 11.8.1: a concatenation is unsigned even when its only operand is signed,
// and one copy of a signed operand is a concatenation too.
module t;
  logic signed [3:0] s = -4'sd1;
  int                r;
  initial begin
    r = {s};
    $display("concatenated %0d", r);
    r = {1{s}};
    $display("replicated %0d", r);
  end
endmodule
