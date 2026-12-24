module top;
  int x;
  int q [$];
  initial begin
    q = {x, {}};
  end
endmodule
