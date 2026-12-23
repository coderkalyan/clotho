module top;
  task inner;
    #5;
  endtask
  task outer;
    inner();
    #3;
  endtask
  initial begin
    #1;
    outer();
    $display("returned at %0d", $time);
  end
endmodule
