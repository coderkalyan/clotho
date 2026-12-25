// 16.14.3: the count equals the calls made by "sequence_expr |-> (1'b1, increment_match_coverage())",
// so an empty match, which has no end point, does not run the pass statement.
module top;
  bit clk, a;

  task tick(bit va);
    a = va;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  cover sequence (@(posedge clk) a[*0:1]) $display("%0d matched", $time);

  initial begin
    tick(1);
    tick(0);
    tick(1);
  end
endmodule
