// A static task's argument is one variable shared by all calls, so both strobes print its last value.
module top;
  task show(input int n);
    $strobe("n=%0d", n);
  endtask

  initial begin
    show(1);
    show(2);
    #10 $finish;
  end
endmodule
