module top;
  task automatic t();
    logic x;
    force x = 1'b1;
  endtask
  initial t();
endmodule
