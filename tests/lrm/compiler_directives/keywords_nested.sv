// Pairs of `begin_keywords and `end_keywords nest. `end_keywords returns to the
// version in effect before the matching `begin_keywords, the last one to the
// default of the tool (22.14).
`begin_keywords "1364-2001"
module a;
  reg [3:0] logic;
  initial begin logic = 1; $display("a %0d", logic); end
endmodule
`begin_keywords "1800-2005"
module b;
  logic [3:0] v;
  initial begin v = 2; #1 $display("b %0d", v); end
endmodule
`end_keywords
module c;
  reg [3:0] logic;
  initial begin logic = 3; #2 $display("c %0d", logic); end
endmodule
`end_keywords
module d;
  logic [3:0] v;
  initial begin v = 4; #3 $display("d %0d", v); end
endmodule
