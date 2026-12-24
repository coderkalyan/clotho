// 6.5, 10.3.4, 28.3.2: a primitive, a continuous assignment and a variable behind an output
// port all drive a net with strong strength when none is given.
module drv(input wire en, output logic o);
  always_comb o = en ? 1'b1 : 1'bz;
endmodule

module top;
  logic [2:0] e;
  wire w;
  bufif1 b1 (w, 1'b1, e[0]);
  assign w = e[1] ? 1'b0 : 1'bz;
  drv u (e[2], w);
  task show(input logic [2:0] s);
    e = s;
    #1 $display("%b %v", s, w);
  endtask
  initial begin
    show(3'b001);
    show(3'b010);
    show(3'b100);
    show(3'b011);
    show(3'b110);
    show(3'b101);
    show(3'b000);
  end
endmodule
