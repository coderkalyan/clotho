module top;
  task show(input var a);
    $display("a=%b", a);
  endtask
  initial show(1'b1);
endmodule
