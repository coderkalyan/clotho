// The two equivalent forms of 10.11: in either, low12[11:4] and high12[7:0]
// share the same wires.
module by_slices(input [11:0] dlow, dhigh);
  wire [15:0] bus16;
  wire [11:0] low12, high12;
  assign low12 = dlow;
  assign high12 = dhigh;
  alias bus16[11:0] = low12;
  alias bus16[15:4] = high12;
endmodule

module by_concat(input [11:0] dlow, dhigh);
  wire [15:0] bus16;
  wire [11:0] low12, high12;
  assign low12 = dlow;
  assign high12 = dhigh;
  alias bus16 = {high12, low12[3:0]};
  alias high12[7:0] = low12[11:4];
endmodule

module top;
  logic [11:0] dlow, dhigh;
  by_slices s(dlow, dhigh);
  by_concat c(dlow, dhigh);

  initial begin
    dlow = 12'habc; dhigh = 'z;
    #1 $display("slices, low driven: bus16=%h high12=%h", s.bus16, s.high12);
    $display("concat, low driven: bus16=%h high12=%h", c.bus16, c.high12);
    dlow = 'z; dhigh = 12'h123;
    #1 $display("slices, high driven: bus16=%h low12=%h", s.bus16, s.low12);
    $display("concat, high driven: bus16=%h low12=%h", c.bus16, c.low12);
    $finish;
  end
endmodule
