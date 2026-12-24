// 16.17: the attempt begins at the next clocking event, not at one that has just occurred.
module top;
  bit clk, a;

  task tick(bit va);
    a = va;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    @(posedge clk);
    expect (@(posedge clk) a)
      $display("%0d pass", $time);
    else
      $display("%0d fail", $time);
  end

  initial begin
    tick(1);
    tick(0);
    tick(1);
  end
endmodule
