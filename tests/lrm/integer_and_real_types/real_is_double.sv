// 6.12, 11.4.5: real, and realtime with it, is a C double: 53 significant bits, no
// fewer and no more, and == compares all of them.
module top;
  real     r, s;
  realtime t;
  initial begin
    r = 9007199254740991.0;
    t = 9007199254740991.0;
    $display("real %.0f", r);
    $display("realtime %.0f", t);
    r = 9007199254740992.0;
    s = r + 0.25;
    $display("excess precision lost %b", s == r);
    r = 0.1;
    s = r + 0.2;
    $display("0.1 + 0.2 == 0.3: %b", s == 0.3);
    r = -1.5;
    $display("bits %h", $realtobits(r));
  end
endmodule
