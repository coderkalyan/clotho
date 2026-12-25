// The size of a cast must be a constant.
module top;
  int n = 4;
  int x, y;
  initial begin
    y = n'(x);
    $display("done");
  end
endmodule
