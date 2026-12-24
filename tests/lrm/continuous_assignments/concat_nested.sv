// A nested concatenation of nets and part-selects is a legal target.
module top;
  wire x, z;
  wire [3:0] y;
  assign {x, {y[2:1], z}} = 4'b1011;
  initial #1 $display("x=%b y=%b z=%b", x, y, z);
endmodule
