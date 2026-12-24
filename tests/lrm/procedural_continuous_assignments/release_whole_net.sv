// 10.6.2: releasing a whole net ends the forces on its selects. By a ruling on 10.6.2,
// releasing one bit of a net forced as a whole frees only that bit, and the others still
// follow the source of the force.
module top;
  logic [3:0] d = 4'b0000;
  logic [3:0] x = 4'b1111;
  wire [3:0] w;

  assign w = d;

  initial begin
    #1 force w[0] = 1'b1;
    force w[3:2] = 2'b11;
    #1 $display("selects forced: %b", w);
    release w;
    #1 $display("net released: %b", w);

    force w = x;
    #1 release w[0];
    #1 $display("net forced, bit 0 released: %b", w);
    x = 4'b0101;
    #1 $display("source changed: %b", w);
    release w;
    #1 $display("net released again: %b", w);
  end
endmodule
