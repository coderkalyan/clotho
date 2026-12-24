// 16.14.8 k): s #=# p is nonvacuous if s matches and p is nonvacuous at the following tick.
module top;
  bit clk, a, b, c;

  task tick(bit va, bit vb, bit vc);
    a = va; b = vb; c = vc;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover property (@(posedge clk) a #=# (b |-> c)) $display("%0d nonvacuous", $time);

  initial begin
    $assertvacuousoff;
    tick(1, 1, 1);
    tick(1, 0, 0);  // tick 1 is vacuous
    tick(0, 1, 1);  // tick 2 is nonvacuous
  end
endmodule
