// 6.20.2: a full data type fixes the width even when it is signed and has no range.
module top;
  parameter int A = 8'hFF;
  parameter logic signed B = 8'hFF;
  initial begin
    $display("int %0d %0d", $bits(A), A);
    $display("logic signed %0d %0d", $bits(B), B);
  end
endmodule
