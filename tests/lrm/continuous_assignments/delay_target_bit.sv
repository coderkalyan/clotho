// The comparisons that schedule and cancel a delayed update use the whole value of a packed
// 2-state variable, up to bit 63.
module top;
  bit [63:0] bi;
  bit [63:0] b;
  assign #10 b = bi;

  task show;
    $display("%0d bit      %h", $time, b);
  endtask

  initial begin
    bi = 64'd0;
    #20 bi[63] = 1'b1;
    #9 show;
    #2 show;
    #9 bi[63] = 1'b0;
    #4 bi[63] = 1'b1;
    #7 show;
    #4 show;
  end
endmodule
