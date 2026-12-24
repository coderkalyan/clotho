// 11.3.6: the value of an assignment to a 2-state variable has no x or z.
module top;
  bit [3:0] b;
  logic [3:0] l;
  initial begin
    l = (b = 4'b1x0z);
    $display("l=%b b=%b", l, b);
  end
endmodule
