// A ref argument without static shall not be traced by $monitor, whatever is passed to it.
module top;
  int a;

  task automatic watch(ref int r);
    $monitor("r=%0d", r);
  endtask

  initial begin
    watch(a);
    a = 1;
    #10 $finish;
  end
endmodule
