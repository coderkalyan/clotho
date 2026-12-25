// A longer literal assigned to a character is truncated on the left, as for
// any byte: only its last character is stored.
module t;
  string s;
  initial begin
    s = "Hi";
    s[0] = "cough";
    $display("[%s] %0d", s, s.len());
  end
endmodule
