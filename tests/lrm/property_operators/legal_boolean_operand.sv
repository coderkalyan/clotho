// 16.7: a negated Boolean is a legal operand of a sequence operator, unlike the
// negated property in not_in_sequence.
// Column k of A and B holds the values that the attempt from tick k reads. The
// sequence matches in attempts 1 and 2.
module legal_boolean_operand;
  bit clk;
  int n;  // the current tick
  logic [0:3] A = 4'b1110;
  logic [0:3] B = 4'b1000;
  wire a = A[n], b = B[n-1];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) a ##1 (!b)) pass++; else fail++;

  initial begin
    repeat (8) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
