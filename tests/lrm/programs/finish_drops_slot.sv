// 24.3, 9.2.3, 20.2: after the implicit $finish only final procedures run. The
// Re-NBA update, the design process that the program woke and the $strobe of the
// same time slot do not.
module top;
  logic a = 0, b = 0;
  p u();
  always @(a) $display("pending update ran");
  always @(b) $display("woken process ran");
  final $display("final a=%b b=%b", a, b);
endmodule

program p;
  initial begin
    #1 top.b = 1;
    top.a <= 1;
    $strobe("strobe ran");
  end
endprogram
