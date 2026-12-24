// 28.16 with 9.4.1. Ruling, 9.4.1 speaks only of procedural delays: for gates and nets too,
// a delay with any x or z bit is zero.
module top;
  logic a = 0;
  wire gx, gz;
  wire #(4'b1x10) nw;
  buf #(4'b1x10) g1(gx, a);
  buf #(4'b1z10) g2(gz, a);
  assign nw = a;
  initial begin
    #100 a = 1;
    #1 $display("x in a gate delay: %b", gx);
    $display("z in a gate delay: %b", gz);
    $display("x in a net delay: %b", nw);
    $finish;
  end
endmodule
