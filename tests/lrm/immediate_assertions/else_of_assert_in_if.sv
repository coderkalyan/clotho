// 16.3 (Syntax 16-1), 12.4: an else belongs to the nearest preceding statement that can still take one:
// to an assertion inside an if, with or without a pass statement.
module top;
  logic a, b;
  initial begin
    for (int i = 0; i < 4; i++) begin
      {a, b} = i[1:0];
      $display("a=%0d b=%0d", a, b);
      if (a) assert (b) else $display("one else: assert failed");
      if (a) assert (b) else $display("two elses: assert failed");
      else $display("two elses: if not taken");
      if (a) assert (b) $display("pass and else: assert passed"); else $display("pass and else: assert failed");
    end
  end
endmodule
