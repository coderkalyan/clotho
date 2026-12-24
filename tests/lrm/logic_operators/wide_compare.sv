// 11.4.4, 11.4.5: === uses every bit of operands wider than a machine word, and
// the sign of a signed comparison is the top bit of the operand.
module t;
  logic [99:0] a = 100'h1000000000000000000000000;
  logic [99:0] c = 100'h2000000000000000000000000;
  logic signed [99:0] minus1 = -100'sd1;
  logic signed [99:0] minus2 = -100'sd2;
  logic signed [99:0] plus1 = 100'sd1;
  initial begin
    $display("differ only in high part ===: %b", a === c);
    $display("signed -1 < 1: %b", minus1 < plus1);
    $display("signed -2 < -1: %b", minus2 < minus1);
  end
endmodule
