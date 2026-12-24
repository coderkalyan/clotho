// A.8.4, 11.4.12: a replication can be selected from like a concatenation.
module t;
  logic [3:0] a = 4'b1100;
  initial $display("%b", {2{a}}[4:1]);
endmodule
