// atoi() scans leading decimal digits and underscores and stops at anything
// else.
module t;
  string s;
  initial begin
    s = "123";
    $display("digits %0d", s.atoi());
    s = "42abc7";
    $display("letter %0d", s.atoi());
    s = "1_000";
    $display("underscore %0d", s.atoi());
    s = "_7";
    $display("leading underscore %0d", s.atoi());
    s = "010";
    $display("leading zero %0d", s.atoi());
    s = "8'd5";
    $display("sized literal %0d", s.atoi());
  end
endmodule
