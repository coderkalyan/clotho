// 9.2.2.1: a general purpose always procedure may contain every kind of
// blocking statement; the restrictions belong to the other three forms.
module top;
  logic clk = 0, go = 0;

  task pause();
    #1;
  endtask

  always begin
    #1 $display("delay done at %0d", $time);
    @(posedge clk) $display("event done at %0d", $time);
    wait (go) $display("wait done at %0d", $time);
    fork
      #1;
      #2;
    join
    $display("join done at %0d", $time);
    pause();
    $display("task done at %0d", $time);
    $finish;
  end

  initial begin
    #5 clk = 1;
    #2 go = 1;
  end
endmodule
