// 5.9: a triple-quoted string may hold newlines and " characters directly. Fewer
// than three quotes in a row do not end it.
module t;
  initial begin
    $display("""one "two" three
  four""");
    $display("""five""six""");
  end
endmodule
