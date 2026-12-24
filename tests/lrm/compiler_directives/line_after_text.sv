// Only white space may be on the line of a `line directive (22.12), also before
// it.
module t;
  int unused; `line 5 "orig.v" 0
endmodule
