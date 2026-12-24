// 20.10 (Syntax 20-11): the finish number is written as 0, 1 or 2; a parameter is not one of these.
module top;
  parameter int L = 1;
  logic a = 1;
  initial begin
    if (!a) $fatal(L, "bad");
    $display("done");
  end
endmodule
