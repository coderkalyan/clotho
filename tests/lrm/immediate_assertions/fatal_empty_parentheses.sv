// 20.10 (Syntax 20-11): $fatal with parentheses needs a finish number, unlike the other three tasks.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    if (!a) $fatal();
    $display("done");
  end
endmodule
