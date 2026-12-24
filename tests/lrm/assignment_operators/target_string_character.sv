// 11.4.1, 11.4.2, 6.16: a character of a string is a byte that can be read and written in place.
// 6.16.2, 6.16.3: outside the string a character reads as 0 and a write changes nothing.
module top;
  string s;
  int y;
  initial begin
    s = "adz";
    s[0] += 2;
    $display("compound s=%s", s);
    y = s[1]++;
    $display("postfix y=%0d s=%s", y, s);
    y = --s[2];
    $display("prefix y=%0d s=%s", y, s);
    s[3] += 1;
    $display("past the end s=%s len=%0d", s, s.len());
    s[-1] += 1;
    $display("before the start s=%s len=%0d", s, s.len());
    y = s[3]++;
    $display("outside y=%0d s=%s len=%0d", y, s, s.len());
    s[0] = 8'hff;
    y = s[0]++;
    $display("signed y=%0d code=%0d", y, s[0] & 8'hff);
    y = ++s[0];
    $display("wrapped y=%0d code=%0d", y, s[0] & 8'hff);
  end
endmodule
