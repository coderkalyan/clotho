// 14.16: the driver that a clocking output creates on a net is 'z until the first
// drive, so other drivers (a primitive, an output port) decide the net's value.
module source(output logic q);
  assign q = 1;
endmodule

module t;
  bit clk;
  bit one = 1;
  wire a, b, c;
  buf (b, one);
  source s(c);
  clocking cb @(posedge clk);
    output a, b, c;
  endclocking
  initial #5 clk = 1;
  initial #6 $display("a=%b b=%b c=%b", a, b, c);
endmodule
