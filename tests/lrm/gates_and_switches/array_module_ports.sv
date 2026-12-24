// 28.3.6: each instance gets a part-select as wide as its port, or the whole if the widths match.
module driver (output [3:0] out, input [3:0] in, input [3:0] flip, input en);
  assign out = en ? in ^ flip : 4'bzzzz;
endmodule

module top;
  logic [15:0] busin = 16'h1234;
  logic [3:0] flip = 4'b1111;
  logic enh, enl;
  wire [7:0] bushigh, buslow;
  driver busar [3:0] (.out({bushigh, buslow}), .in(busin), .flip(flip),
                      .en({enh, enh, enl, enl}));
  initial begin
    enh = 1'b1; enl = 1'b0;
    #1 $display("high=%b low=%b", bushigh, buslow);
    enh = 1'b0; enl = 1'b1;
    #1 $display("high=%b low=%b", bushigh, buslow);
  end
endmodule
