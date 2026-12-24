// 16.17: two processes blocked in the same expect statement each wait with their own variables.
module top;
  bit clk;
  integer data;

  task automatic wait_for(integer value);
    expect (@(posedge clk) ##[1:10] data == value)
      $display("%0d got %0d", $time, value);
    else
      $display("%0d no %0d", $time, value);
  endtask

  initial
    fork
      wait_for(5);
      wait_for(3);
    join

  initial
    for (int i = 1; i <= 12; i++) begin
      data = i;
      #5 clk = 1;
      #5 clk = 0;
    end
endmodule
