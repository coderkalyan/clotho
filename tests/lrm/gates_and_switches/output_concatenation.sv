// 28.3, 4.9.6: the output terminal of a single gate can be a concatenation of one bit.
module top;
  logic a;
  wire y;
  and g1 ({y}, a, 1'b1);
  initial begin
    a = 1'b1;
    #1 $display("a=%b concatenation %b", a, y);
    a = 1'b0;
    #1 $display("a=%b concatenation %b", a, y);
  end
endmodule
