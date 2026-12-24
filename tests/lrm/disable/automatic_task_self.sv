// A task that disables itself does not just return: all concurrent executions end,
// also those of an automatic task (9.6.2, example 4).
module top;
  task automatic t(input int d, input bit quit);
    #d;
    if (quit)
      disable t;
    $display("rest of t");
  endtask

  initial begin
    t(5, 1);
    #1 $display("caller 1 at %0d", $time);
  end

  initial begin
    t(10, 0);
    #2 $display("caller 2 at %0d", $time);
  end
endmodule
