module top;
  int seed, r;
  initial begin
    seed = 1;
    r = $dist_normal(seed, 5);
    $display("done");
  end
endmodule
