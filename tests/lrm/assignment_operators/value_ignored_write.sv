// 11.3.6: the value is the stacked one, not what the target holds afterwards.
// 6.16: writing 0 to a character of a string is ignored.
// 10.6.2: a forced variable ignores procedural assignments.
module top;
  string s;
  byte b;
  int v, y;
  initial begin
    s = "ab";
    b = 8'h55;
    b = (s[0] = 8'h00);
    $display("string = b=%0d s=%s", b, s);
    b = 8'h55;
    b = (s[0] &= 0);
    $display("string &= b=%0d s=%s", b, s);
    force v = 5;
    #1 y = (v = 3);
    $display("forced = y=%0d v=%0d", y, v);
    y = v++;
    $display("forced v++ y=%0d v=%0d", y, v);
    y = ++v;
    $display("forced ++v y=%0d v=%0d", y, v);
  end
endmodule
