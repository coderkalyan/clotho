// 12.7, footnote 18: var may start a loop variable declaration.
module t;
  int n;

  initial begin
    for (var type(n) i = 0; i < 2; i++) $display("%0d", i);
  end
endmodule
