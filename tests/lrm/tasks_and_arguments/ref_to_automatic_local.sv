module top;
  int y;
  task automatic depth(input int n, ref int r);
    int below;
    if (n > 0) depth(n - 1, below);
    r = below + 1;
  endtask
  initial begin
    depth(2, y);
    $display("y=%0d", y);
  end
endmodule
