// 9.2.2.2.1, 9.4.2.2, 10.6.2: a block with an inferred sensitivity list reads nothing by a
// release, so a force of the released variable does not wake it. The same for a release in
// a function that the block calls.
module top;
  logic t = 0;
  logic a = 1;
  logic v, w, x;
  assign #1 v = a;
  assign #1 w = a;
  assign #1 x = a;
  always @* if (!t) release v;
  always_comb if (!t) release w;
  function void free_x();
    release x;
  endfunction
  always_comb if (!t) free_x();
  initial begin
    #10 force v = 0;
    force w = 0;
    force x = 0;
    #1 $display("%b %b %b", v, w, x);
  end
endmodule
