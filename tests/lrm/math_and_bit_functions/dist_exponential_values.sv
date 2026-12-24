// 20.14.2, Annex N: $dist_exponential(seed, mean).
module top;
  int seed, r;
  initial begin
    seed = 1;
    repeat (3) begin
      r = $dist_exponential(seed, 100);
      $display("%0d", r);
    end
    $display("seed %0d", seed);
  end
endmodule
