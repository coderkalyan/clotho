// 16.17: expect starts one attempt only; its failure executes the else statement and unblocks.
module top;
  bit clk, a, b;

  task tick(bit va, bit vb);
    a = va; b = vb;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    expect (@(posedge clk) a ##1 b)
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
    $display("%0d after", $time);
  end

  initial begin
    tick(0, 0);
    tick(1, 0);  // a match begins here, too late
    tick(0, 1);
  end
endmodule
