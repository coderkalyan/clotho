module top;
  int a [2] = '{1, 2};
  int b [3] = '{1, 2, 3};
  initial begin
    $display("%b", a == b);
  end
endmodule
