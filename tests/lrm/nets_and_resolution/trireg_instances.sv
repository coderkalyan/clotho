// 6.6.4: a trireg in each instance of a module holds its own charge.
module node(input wire d, output wire q);
  trireg t;
  assign t = d;
  assign q = t;
endmodule

module top;
  logic d1, d2;
  wire q1, q2;
  node u1 (d1, q1);
  node u2 (d2, q2);
  initial begin
    d1 = 1'b1;
    d2 = 1'b0;
    #1 d1 = 1'bz;
    d2 = 1'bz;
    #1 $display("%b %b", q1, q2);
  end
endmodule
