// 20.14.1, Annex N: the values and the seeds that $random(seed) produces, with
// a 4-state seed.
module top;
  integer seed;
  int r;
  initial begin
    seed = 1;
    repeat (3) begin
      r = $random(seed);
      $display("%0d seed %0d", r, seed);
    end
  end
endmodule
