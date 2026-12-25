// 7.10.1: a write to a negative index is ignored, with a warning. A signed 2-bit
// index of -1 is negative too, not 3.
module top;
  int q[$] = {1, 2, 3, 4};
  int i = -1;
  logic signed [1:0] narrow = 2'sb11;

  initial begin
    q[i] = 9;
    $display("int %0d: %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
    q[narrow] = 9;
    $display("2 bits %0d: %0d %0d %0d %0d", q.size(), q[0], q[1], q[2], q[3]);
  end
endmodule
