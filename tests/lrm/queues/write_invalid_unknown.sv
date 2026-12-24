// 7.10.1: a write is ignored, with a warning, when any bit of the index is x. The
// index here would be 0 or 1 if the x were given a value.
module top;
  int q[$] = {1, 2};
  logic [1:0] i = 2'b0x;

  initial begin
    q[i] = 9;
    $display("%0d: %0d %0d", q.size(), q[0], q[1]);
  end
endmodule
