// 20.14.2, Annex N: $dist_erlang(seed, k_stage, mean).
module top;
  int seed, r;
  initial begin
    seed = 1;
    r = $dist_erlang(seed, 3, 1000);
    $display("3 stages %0d seed %0d", r, seed);
    r = $dist_erlang(seed, 2, 1000);
    $display("2 stages %0d seed %0d", r, seed);
  end
endmodule
