// 28.4, 28.6, 28.7: a primitive drives its output even if no input ever changes, and a literal
// x, z or 0 on a terminal follows Tables 28-3, 28-5 and 28-6 like any other value.
module top;
  logic a = 1'b1;
  wire o1, o2, o3, o4, o5, o6, o7, o8, o9;
  and    g1 (o1, 1'b1, 1'b1);
  bufif1 g2 (o2, 1'b0, 1'b1);
  nmos   g3 (o3, 1'b1, 1'b1);
  nmos   g4 (o4, 1'bz, 1'b1);
  pmos   g5 (o5, 1'bz, 1'b0);
  nmos   g6 (o6, 1'bx, 1'b1);
  bufif1 g7 (o7, 1'bz, 1'b1);
  xor    g8 (o8, a, 1'bx);
  and    g9 (o9, a, 1'b0);
  initial begin
    #1;
    $display("and 1 1    %b", o1);
    $display("bufif1 0 1 %b", o2);
    $display("nmos 1 1   %b", o3);
    $display("nmos z 1   %b", o4);
    $display("pmos z 0   %b", o5);
    $display("nmos x 1   %b", o6);
    $display("bufif1 z 1 %b", o7);
    $display("xor a x    %b", o8);
    $display("and a 0    %b", o9);
  end
endmodule
