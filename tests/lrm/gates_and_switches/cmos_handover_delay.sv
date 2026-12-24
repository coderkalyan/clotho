// 28.9: cmos is treated as an nmos and a pmos, each with the delays of the instance. When the
// nmos turns off as the pmos turns on, the output is z between the two delays.
module top;
  logic n = 1'b1, p = 1'b1;
  wire o;
  cmos #(8, 3, 2) s1 (o, 1'b1, n, p);
  initial begin
    #20 n = 1'b0; p = 1'b0;
    #1 $display("+1 %v", o);
    #3 $display("+4 %v", o);
    #5 $display("+9 %v", o);
  end
endmodule
