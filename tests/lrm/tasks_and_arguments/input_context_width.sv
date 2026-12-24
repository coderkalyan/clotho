module top;
  logic [7:0] p = 8'hff;
  logic [7:0] q = 8'h01;
  task show(input logic [15:0] a);
    $display("%h", a);
  endtask
  initial show(p + q);
endmodule
