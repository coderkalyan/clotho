// 10.4.2, Syntax 10-3: new[] is a source of blocking assignments only (7.5.1).
module top;
  int d [];

  initial begin
    d <= new[2];
  end
endmodule
