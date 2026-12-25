// 20.10 (Syntax 20-11), 20.2: the finish number is 0, 1 or 2.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    if (!a) $fatal(3, "bad");
    $display("done");
  end
endmodule
