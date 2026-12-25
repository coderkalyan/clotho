// 18.13.1: the seed of $urandom is an input; a variable passed as the seed is
// not updated, unlike the seed of $random.
module top;
  int seed;

  initial begin
    seed = 7;
    repeat (3) void'($urandom(seed));
    $display("seed=%0d", seed);
  end
endmodule
