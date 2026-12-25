// Annex N, rtl_dist_uniform(): an end equal to the largest integer takes a
// branch of its own, and so does the full range, which is $random.
module top;
  int seed, r;
  initial begin
    seed = 1;
    repeat (3) begin
      r = $dist_uniform(seed, 0, 32'sh7fffffff);
      $display("from 0 %0d", r);
    end
    seed = 1;
    repeat (2) begin
      r = $dist_uniform(seed, 32'sh80000000, 32'sh7fffffff);
      $display("full range %0d", r);
    end
  end
endmodule
