// === and !== accept operands of any type but real, strings included.
module t;
  string a, b, c;
  initial begin
    a = "abc";
    b = "abd";
    c = "abc";
    $display("%b %b", a === c, a !== c);
    $display("%b %b", a === b, a !== b);
  end
endmodule
