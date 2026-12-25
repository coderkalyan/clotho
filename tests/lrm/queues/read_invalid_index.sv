// 7.10.1: a read with an index outside 0...$ or with an x or z bit gives the value
// of a nonexistent element, x for integer. The full value of the index counts,
// with its sign, whatever its width.
module top;
  integer q[$] = {1, 2, 3, 4};
  integer none[$];
  int i;
  logic [1:0] u;
  logic signed [1:0] narrow = 2'sb11;
  longint wide = 64'sh1_0000_0000;
  bit [127:0] huge = 128'h1_0000_0000_0000_0001;

  initial begin
    i = -1;
    $display("negative %0d", q[i]);
    i = 4;
    $display("size %0d", q[i]);
    u = 2'b0x;
    $display("x bit %0d", q[u]);
    u = 2'b0z;
    $display("z bit %0d", q[u]);
    $display("signed 2 bits %0d", q[narrow]);
    $display("64 bits %0d", q[wide]);
    $display("128 bits %0d", q[huge]);
    $display("last of empty %0d", none[$]);
    $display("sizes %0d %0d", q.size(), none.size());
  end
endmodule
