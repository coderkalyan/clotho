// The length follows each assignment, up and down.
module t;
  string s;
  initial begin
    s = "abc";
    $display("[%s] %0d", s, s.len());
    s = "a much longer value";
    $display("[%s] %0d", s, s.len());
    s = "xy";
    $display("[%s] %0d", s, s.len());
    s = "";
    $display("[%s] %0d", s, s.len());
  end
endmodule
