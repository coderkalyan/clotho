module top;
  int q [$];
  bit same;
  initial begin
    same = q == {};
  end
endmodule
