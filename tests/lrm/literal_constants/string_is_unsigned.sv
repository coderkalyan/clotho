// 5.9: a string literal operand is an unsigned constant, also when its first
// character has the top bit set.
module t;
  shortint s;
  initial begin
    s = "\xff";
    $display("extended %h", s);
    $display("compared %b", "\xff" > 8'sh00);
  end
endmodule
