module top;
  int d [];
  int q [$];
  task automatic show_later(int y [], int z [$]);
    #2 $display("%0d %0d: %0d %0d", y.size(), z.size(), y[0], z[0]);
  endtask
  initial begin
    d = '{3, 4};
    q = '{5, 6};
    fork
      show_later(d, q);
    join_none
    #1 d[0] = 9;
    q = '{9};
    #3 $finish;
  end
endmodule
