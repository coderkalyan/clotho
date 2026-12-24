module top;
  int y;
  task classify(input int n, output int r);
    r = 1;
    if (n < 0) return 3;
    r = 2;
  endtask
  initial begin
    classify(-4, y);
    $display("negative %0d", y);
    classify(4, y);
    $display("positive %0d", y);
  end
endmodule
