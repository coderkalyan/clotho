module top;
  int a [2] = '{1, 2};
  integer b [2] = '{1, 2};
  initial begin
    $display("%b", a == b);
  end
endmodule
