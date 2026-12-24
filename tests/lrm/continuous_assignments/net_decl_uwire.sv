// An assignment in a uwire declaration is continuous, as for any other net.
module top;
  logic [3:0] a;
  uwire [3:0] w = a + 4'd1;
  initial begin
    a = 4'd5;
    #1 $display("w=%0d", w);
    a = 4'd9;
    #1 $display("w=%0d", w);
  end
endmodule
