// 20.14.1, 5.6.3: $random without a seed, with or without empty parentheses,
// returns a new 32-bit number at each call. Whatever its first seed, the
// Annex N generator never gives the same number three times in a row.
module top;
  int a, b, c;
  initial begin
    a = $random;
    b = $random();
    c = $random;
    $display("all equal %b", a == b && b == c);
    $display("bits %0d", $bits($random));
  end
endmodule
