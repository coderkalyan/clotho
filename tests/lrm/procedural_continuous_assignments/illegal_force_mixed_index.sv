// 6.5, 10.6.2: m[i] can select m[0], which has mixed assignments.
module top;
  logic [7:0] m [2];
  int i = 1;
  assign m[0][3:0] = 4'h3;
  initial m[0][7:4] = 4'h1;
  initial force m[i] = 8'hff; // illegal
endmodule
