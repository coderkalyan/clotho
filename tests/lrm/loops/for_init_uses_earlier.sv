// 12.7.1: a local variable's initializer can use the earlier local variables.
module t;
  int i;

  initial begin
    i = 50;
    for (int i = 2, j = i + 10; i < 4; i++, j++)
      $display("%0d %0d", i, j);
  end
endmodule
