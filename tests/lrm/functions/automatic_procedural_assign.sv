// 6.21: an automatic variable shall not be written with a procedural continuous
// assignment.
module top;
  initial begin
    automatic int n;
    assign n = 1;
    #1 $display("done");
  end
endmodule
