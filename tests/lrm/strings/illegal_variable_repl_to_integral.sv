module t;
  logic [15:0] r;
  int n;
  initial begin
    n = 1;
    r = {n{"Hi"}};
  end
endmodule
