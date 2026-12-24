// 16.14.8 h): s |=> p is nonvacuous if s matches and p is nonvacuous at the following tick.
module top;
  bit clk, a, b, c;

  task tick(bit va, bit vb, bit vc);
    a = va; b = vb; c = vc;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) a |=> (b |-> c))
    $display("%0d nonvacuous", $time);
  else
    $display("%0d fail", $time);

  initial begin
    $assertvacuousoff;
    tick(1, 0, 0);
    tick(0, 1, 1);  // tick 1 is nonvacuous
    tick(1, 1, 1);
    tick(0, 0, 0);  // tick 3 is vacuous
  end
endmodule
