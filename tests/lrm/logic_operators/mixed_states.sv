// 11.3.4: with one 2-state and one 4-state operand, the result is the same as if
// both were 4-state.
module t;
  bit   [3:0] b = 4'b0101;
  logic [3:0] l = 4'b01xz;
  logic cx = 1'bx;
  initial begin
    $display("&: %b", b & l);
    $display("|: %b", b | l);
    $display("^: %b", b ^ l);
    $display("==: %b", b == l);
    $display("===: %b", b === l);
    $display("<: %b", b < l);
    $display("==? pattern 4-state: %b", b ==? l);
    $display("==? pattern 2-state: %b", l ==? b);
    $display("<< x: %b", b << cx);
    $display("x ? 2-state : 4-state: %b", cx ? b : l);
  end
endmodule
