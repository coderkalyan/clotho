// Between two `" too, `` joins text and a formal is replaced only as a whole
// identifier (22.5.1), so the x of max stays.
`define NAME(x) `"x``_max`"
module t;
  initial $display(`NAME(clock));
endmodule
