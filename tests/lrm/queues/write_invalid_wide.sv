// 7.10.1: the value of the index decides, not its low 32 or 64 bits, which are 0
// and 1 here. The write is ignored, with a warning.
module top;
  int q[$] = {1, 2};
  longint wide = 64'sh1_0000_0000;
  bit [127:0] huge = 128'h1_0000_0000_0000_0001;

  initial begin
    q[wide] = 9;
    $display("64 bits %0d: %0d %0d", q.size(), q[0], q[1]);
    q[huge] = 9;
    $display("128 bits %0d: %0d %0d", q.size(), q[0], q[1]);
  end
endmodule
