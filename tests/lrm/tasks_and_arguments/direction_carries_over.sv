module top;
  int y;
  int z;
  task spread(input int n, output int a, int b);
    a = n;
    b = n + 1;
  endtask
  initial begin
    spread(5, y, z);
    $display("y=%0d z=%0d", y, z);
  end
endmodule
