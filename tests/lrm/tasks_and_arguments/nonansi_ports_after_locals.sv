module top;
  int r;
  task scale;
    int twice;
    input int n;
    output int y;
    twice = n + n;
    y = twice + 1;
  endtask
  initial begin
    scale(7, r);
    $display("r=%0d", r);
  end
endmodule
