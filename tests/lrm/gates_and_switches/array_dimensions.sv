// 28.3.5, Syntax 28-1: by ruling, a gate array may have several dimensions, and a dimension may
// be a size such as [4], although 28.3.5 describes one range with a colon.
module top;
  logic [3:0] a = 4'b1101, b = 4'b1011;
  wire [3:0] o1, o2;
  buf g1 [4] (o1, a);
  and g2 [2][1:0] (o2, a, b);
  initial begin
    #1;
    $display("[4]      %b", o1);
    $display("[2][1:0] %b", o2);
  end
endmodule
