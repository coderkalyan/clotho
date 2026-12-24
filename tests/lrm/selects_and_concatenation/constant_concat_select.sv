// 11.2.1, A.8.4: concatenations, replications and selects of constants are
// constant expressions, usable for a parameter and for a range.
module t;
  localparam logic [7:0] P = {4'hA, {2{2'b01}}};
  localparam logic [3:0] Q = P[6:3];
  localparam logic [1:0] R = {P, Q}[9:8];
  logic [Q-1:0] z;
  initial $display("%h %h %b %0d", P, Q, R, $bits(z));
endmodule
