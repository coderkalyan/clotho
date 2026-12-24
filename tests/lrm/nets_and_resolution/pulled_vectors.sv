// 6.6.5, 6.6.6, 6.7.1: the implied value of tri0, tri1 and supply1 applies to every bit,
// also to bits that no driver reaches.
module top;
  tri1 [3:0] a, b;
  tri0 [3:0] c, p;
  supply1 [3:0] s;
  assign b = 4'bz0z1;
  assign c = 4'bz1z0;
  assign p[1:0] = 2'b11;
  initial begin
    #1;
    $display("tri1 undriven %b", a);
    $display("tri1 some bits z %b", b);
    $display("tri0 some bits z %b", c);
    $display("tri0 select driven %b", p);
    $display("supply1 undriven %b", s);
  end
endmodule
