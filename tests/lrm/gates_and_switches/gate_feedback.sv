// 28.4: gates connected in a loop settle by Table 28-3 and hold their state.
module top;
  logic set_n, reset_n;
  wire q, qb;
  nand g1 (q, set_n, qb);
  nand g2 (qb, reset_n, q);
  initial begin
    set_n = 1'b0; reset_n = 1'b1;
    #1 $display("set   %b %b", q, qb);
    set_n = 1'b1;
    #1 $display("hold  %b %b", q, qb);
    reset_n = 1'b0;
    #1 $display("reset %b %b", q, qb);
    reset_n = 1'b1;
    #1 $display("hold  %b %b", q, qb);
  end
endmodule
