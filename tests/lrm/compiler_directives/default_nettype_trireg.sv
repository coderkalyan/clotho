// `default_nettype trireg makes implicit nets trireg (22.8), which keep their
// value when the driver turns off (6.6.4).
`default_nettype trireg
module t;
  reg d;
  assign w = d;
  initial begin
    d = 1'b1;
    #1 d = 1'bz;
    #1 $display("%b", w);
  end
endmodule
