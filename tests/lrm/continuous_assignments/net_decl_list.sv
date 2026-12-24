// In a net declaration each net has its own assignment, or none.
module top;
  logic a;
  wire p = a, q, r = ~a;
  initial begin
    a = 1;
    #1 $display("p=%b q=%b r=%b", p, q, r);
    a = 0;
    #1 $display("p=%b q=%b r=%b", p, q, r);
  end
endmodule
