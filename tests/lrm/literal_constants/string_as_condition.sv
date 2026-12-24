// 5.9, 11.10.3, 12.4, 11.4.11: a string literal used as a condition is an unsigned number.
// "" is zero and therefore false; "0" is the character 8'h30 and therefore true.
module t;
  initial begin
    if ("") $display("empty true"); else $display("empty false");
    if ("x") $display("x true"); else $display("x false");
    if ("0") $display("digit 0 true"); else $display("digit 0 false");
    $display("conditional %0d %0d", "" ? 1 : 0, "x" ? 1 : 0);
  end
endmodule
