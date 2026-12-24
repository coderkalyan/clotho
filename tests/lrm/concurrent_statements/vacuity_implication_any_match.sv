// 16.14.8 h): with several antecedent matches, one nonvacuous consequent is enough.
module top;
  bit clk, a, b, c;

  task tick(bit va, bit vb, bit vc);
    a = va; b = vb; c = vc;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  assert property (@(posedge clk) (a ##[1:2] 1) |-> (b |-> c))
    $display("%0d nonvacuous", $time);
  else
    $display("%0d fail", $time);

  initial begin
    $assertvacuousoff;
    tick(1, 0, 0);
    tick(0, 0, 0);
    tick(0, 1, 1);  // tick 1: only the last match is nonvacuous
    tick(1, 0, 0);
    tick(0, 1, 1);
    tick(0, 0, 0);  // tick 4: only the first match is nonvacuous
    tick(1, 0, 0);
    tick(0, 0, 0);
    tick(0, 0, 0);  // tick 7: no match is nonvacuous
  end
endmodule
