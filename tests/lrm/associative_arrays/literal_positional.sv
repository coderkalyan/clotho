// 7.9.11: an associative array literal uses index:value; a positional one is illegal.
module top;
  int tab[string];
  initial begin
    tab = '{1, 2, 3};
    $display("num %0d", tab.num());
  end
endmodule
