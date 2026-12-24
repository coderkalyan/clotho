module top;
  int z [8:7];
  task automatic deliver(output int q [$]);
    q = '{5, 6};
  endtask
  initial begin
    z = '{1, 2};
    deliver(z);
    $display("%0d %0d", z[8], z[7]);
    $finish;
  end
endmodule
