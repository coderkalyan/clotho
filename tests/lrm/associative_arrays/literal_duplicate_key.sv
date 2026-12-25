// 10.9.1: a literal shall not specify the same index twice.
module top;
  int tab[string];
  initial begin
    tab = '{"a": 1, "b": 2, "a": 3};
    $display("num %0d", tab.num());
  end
endmodule
