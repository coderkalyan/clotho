// 20.10 (Syntax 20-11): the first argument of $fatal is the finish number, never the message.
module top;
  logic a = 1;
  logic b = 1;
  initial begin
    if (!a) $fatal("bad");
    $display("done");
  end
endmodule
