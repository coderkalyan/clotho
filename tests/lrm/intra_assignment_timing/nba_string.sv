// Nonblocking: a string value is held through the delay.
module t;
  string s = "none", w = "old";
  initial begin
    s <= #2 w;
    w = "new";
    #1 $display("t=1 %s", s);
    #2 $display("t=3 %s", s);
  end
endmodule
