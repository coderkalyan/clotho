// The value written is converted to byte first, so a wide value whose low
// 8 bits are 0 counts as 0 and is ignored.
module t;
  string s;
  int v;
  initial begin
    s = "Hi";
    v = 32'h100;
    s[1] = v;
    $display("index [%s] %0d", s, s.len());
    s.putc(0, v);
    $display("putc [%s] %0d", s, s.len());
    v = 32'h141;
    s.putc(0, v);
    $display("putc [%s] %0d", s, s.len());
  end
endmodule
