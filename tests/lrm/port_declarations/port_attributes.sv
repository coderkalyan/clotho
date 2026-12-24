// Attributes may precede the module keyword, each ANSI port and each non-ANSI
// port declaration. They do not stop a port from inheriting from the previous one.
(* first *) (* second = 2 *)
module ansi((* a = 1, b *) input wire [3:0] x, (* c *) y, (* d *) (* e *) output wire [3:0] z);
  assign z = x ^ y;
endmodule

(* first *)
module nonansi(x, z);
  (* a = 1 *) input [3:0] x;
  (* b *) (* c *) output [3:0] z;
  assign z = ~x;
endmodule

module top;
  wire [3:0] z1, z2;
  ansi u1(4'b1100, 4'b1010, z1);
  nonansi u2(4'b1100, z2);
  initial begin
    #1;
    $display("ansi %b", z1);
    $display("nonansi %b", z2);
  end
endmodule
