// 11.10.2: \0 is a character with the value zero. On the left it cannot be told
// from padding; on the right it counts.
module t;
  initial begin
    $display("left %b", "\0AB" == "AB");
    $display("right %b", "A\0" == "A");
    $display("bits %0d", $bits("A\0"));
  end
endmodule
