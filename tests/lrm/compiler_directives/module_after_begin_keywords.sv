// A design element may follow `begin_keywords or `end_keywords on the same line
// (22.2).
`begin_keywords "1364-2005" module a; reg logic; initial begin logic = 1'b1; $display("a %b", logic); end endmodule
`end_keywords module b; initial #1 $display("b"); endmodule
