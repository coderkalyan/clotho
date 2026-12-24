// Nonblocking: a whole structure with a string member is copied before the delay.
module t;
  typedef struct { int n; string s; } S;
  S c, d;
  initial begin
    c.n = 0;
    c.s = "none";
    d.n = 3;
    d.s = "old";
    c <= #5 d;
    d.n = 9;
    d.s = "new";
    #4 $display("t=4 struct %0d %s", c.n, c.s);
    #2 $display("t=6 struct %0d %s", c.n, c.s);
  end
endmodule
