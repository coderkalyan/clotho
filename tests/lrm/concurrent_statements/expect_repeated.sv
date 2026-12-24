// 16.17: each execution of an expect statement evaluates the property anew, one tick later.
module top;
  bit clk, a;

  task tick(bit va);
    a = va;
    #5 clk = 1;
    #5 clk = 0;
  endtask

  initial begin
    repeat (3)
      expect (@(posedge clk) a)
        $display("%0d pass", $time);
      else
        $display("%0d fail", $time);
    $display("%0d after", $time);
  end

  initial begin
    tick(1);
    tick(0);
    tick(1);
    tick(1);
  end
endmodule
