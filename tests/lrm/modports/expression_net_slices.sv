// 25.5.4, 23.3.3.3, 6.5: inout ports that are slices of one net each drive and
// read their own bits, and drivers of the same slice are resolved.
interface bus;
  wire [7:0] d;
  modport lo (inout .P(d[3:0]));
  modport hi (inout .P(d[7:4]));
endinterface

module pad (interface p);
  logic [3:0] out = 'z;
  wire [3:0] seen;
  assign p.P = out;
  assign seen = p.P;
endmodule

module top;
  bus b();
  pad a(.p(b.lo));
  pad e(.p(b.lo));
  pad c(.p(b.hi));
  initial begin
    #1 a.out = 4'h5;
    #1 $display("low driven: %b", b.d);
    c.out = 4'ha;
    #1 $display("high driven: %b", b.d);
    e.out = 4'h6;
    #1 $display("low driven twice: %b", b.d);
    $display("read back: low %b high %b", a.seen, c.seen);
  end
endmodule
