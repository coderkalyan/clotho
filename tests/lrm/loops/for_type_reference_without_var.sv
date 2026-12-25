// 12.7, footnote 18: a type reference in a variable declaration needs var.
module t;
  int n;

  initial begin
    for (type(n) i = 0; i < 2; i++) $display("%0d", i);
  end
endmodule
