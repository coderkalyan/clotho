// 12.4: a condition with x or z bits is false, so the else statement executes,
// unless at least one of its bits is 1.
module top;
  logic       bit_x = 1'bx;
  logic       bit_z = 1'bz;
  logic [3:0] some_x = 4'b0x00;
  logic [3:0] some_z = 4'b0z00;
  logic [3:0] one_and_x = 4'b1x00;
  logic [3:0] one_and_z = 4'b010z;

  initial begin
    if (bit_x)     $display("bit_x true");     else $display("bit_x false");
    if (bit_z)     $display("bit_z true");     else $display("bit_z false");
    if (some_x)    $display("some_x true");    else $display("some_x false");
    if (some_z)    $display("some_z true");    else $display("some_z false");
    if (one_and_x) $display("one_and_x true"); else $display("one_and_x false");
    if (one_and_z) $display("one_and_z true"); else $display("one_and_z false");
  end
endmodule
