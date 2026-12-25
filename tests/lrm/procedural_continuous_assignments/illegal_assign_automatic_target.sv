module top;
  task automatic t();
    logic x;
    assign x = 1'b1;
  endtask
  initial t();
endmodule
