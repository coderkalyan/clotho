// An unknown value prints a mnemonic when its 0 and 1 parts have the same
// level, and otherwise the two levels as digits, the 0 part first.
module top;
  logic b = 1'bx;
  logic one = 1'b1;
  logic nil = 1'b0;
  wire same, differ;
  assign (pull0, pull1) same = 1'b1;
  assign (pull0, pull1) same = 1'b0;
  // Figure 28-16.
  and (strong1, highz0) n1 (differ, one, b);
  and (strong1, weak0)  n2 (differ, nil, nil);
  initial #1 $display("%v %v", same, differ);
endmodule
