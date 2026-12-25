// 21.3.3, 7.8.7: $swrite assigns its first argument, so a nonexistent nested element given
// there is allocated.
module top;
  string s[int][int];
  initial begin
    $swrite(s[1][2], "w=%0d", 6);
    $display("num %0d value %s", s[1].num(), s[1][2]);
  end
endmodule
