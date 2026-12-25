// 10.9.1, 7.9.11: legal counterpart of literal_duplicate_key and literal_positional.
module top;
  int tab[string];
  initial begin
    tab = '{"a": 1, "b": 2, "c": 3};
    $display("num %0d", tab.num());
  end
endmodule
