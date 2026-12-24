// 16.12.3: not inverts the result of the whole sequence, not of each way in which
// it could match. The attempts from ticks 0, 3, 6 and 9 see b as 01, 10, 00 and
// 11 in the two ticks after them, so only the one from tick 6 passes. The other
// eight have a at 0 and pass.
module not_whole_sequence;
  bit clk;
  int n;  // the current tick
  logic [0:11] A = 12'b100_100_100_100;
  logic [0:11] B = 12'b001_010_000_011;
  wire a = A[n], b = B[n];
  int pass, fail;

  always @(negedge clk) n <= n + 1;

  assert property (@(posedge clk) not (a ##[1:2] b)) pass++; else fail++;

  initial begin
    repeat (24) #5 clk = ~clk;
    $display("pass %0d fail %0d", pass, fail);
    $finish;
  end
endmodule
