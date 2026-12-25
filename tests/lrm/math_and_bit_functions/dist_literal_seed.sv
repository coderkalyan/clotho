module top;
  int r;
  initial begin
    r = $dist_uniform(5, 0, 9);
    $display("done");
  end
endmodule
