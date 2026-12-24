// The expression of an inout port can be a select or a concatenation of nets.
// Values pass both ways, each to its own bits.
module pads(io[3:2], io[1:0], .s({x, y}), en);
  inout [3:0] io;
  inout x;
  inout [1:0] y;
  input en;
  assign io = en ? 4'b0110 : 4'bz;
  assign x = en ? 1'b0 : 1'bz;
  assign y = en ? 2'b11 : 2'bz;
endmodule

module ansi_pads(inout .hi(io[3:2]), inout .lo(io[1:0]), input wire en);
  wire [3:0] io;
  assign io = en ? 4'b0110 : 4'bz;
endmodule

module top;
  logic en;
  wire [1:0] h1, l1, h2, l2;
  wire [2:0] s;
  assign h1 = en ? 2'bz : 2'b10;
  assign l1 = en ? 2'bz : 2'b01;
  assign s = en ? 3'bz : 3'b110;
  assign h2 = en ? 2'bz : 2'b10;
  assign l2 = en ? 2'bz : 2'b01;
  pads u1(h1, l1, s, en);
  ansi_pads u2(.hi(h2), .lo(l2), .en(en));
  initial begin
    en = 1'b0;
    #1;
    $display("in  selects %b", u1.io);
    $display("in  concat %b %b", u1.x, u1.y);
    $display("in  ANSI selects %b", u2.io);
    en = 1'b1;
    #1;
    $display("out selects %b %b", h1, l1);
    $display("out concat %b", s);
    $display("out ANSI selects %b %b", h2, l2);
  end
endmodule
