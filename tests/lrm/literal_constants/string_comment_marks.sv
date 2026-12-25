// 5.9, 5.3: a string literal is the characters between its quotes, so comment
// marks, runs of blanks and a typed tab (09) in it are kept.
module t;
  initial begin
    $display("a // b");
    $display("c /* d */ e");
    $display("f   g");
    $display("tab %h", "h	i");
  end
endmodule
