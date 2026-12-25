// `resetall does not affect the results of `line (22.12). `resetall itself is on
// line 500 of orig.v.
`line 500 "orig.v" 0
`resetall
module t;
  initial $display("%s %0d", `__FILE__, `__LINE__);
endmodule
