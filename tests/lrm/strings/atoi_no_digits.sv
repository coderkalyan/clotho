// atoi() returns 0 when the scan stops before any digit. A sign or a space
// stops it.
module t;
  string s;
  initial begin
    s = "";
    $display("empty %0d", s.atoi());
    s = "abc1";
    $display("letter %0d", s.atoi());
    s = "_";
    $display("underscore %0d", s.atoi());
    s = "-5";
    $display("minus %0d", s.atoi());
    s = "+5";
    $display("plus %0d", s.atoi());
    s = " 5";
    $display("space %0d", s.atoi());
  end
endmodule
