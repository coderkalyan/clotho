// An argument of an automatic task shall not be traced by $monitor.
module top;
  task automatic watch(input int n);
    $monitor("n=%0d", n);
  endtask

  initial begin
    watch(1);
    #10 $finish;
  end
endmodule
