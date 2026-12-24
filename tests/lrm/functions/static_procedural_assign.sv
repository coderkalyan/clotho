// 6.21: a static variable of a block may be written with a procedural continuous
// assignment.
module top;
  initial begin
    static int n;
    assign n = 1;
    #1 $display("%0d", n);
  end
endmodule
