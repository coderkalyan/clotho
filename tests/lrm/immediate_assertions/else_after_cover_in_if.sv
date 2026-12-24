// 16.3 (Syntax 16-1), 12.4: a cover has no else of its own, so an else after one belongs to the enclosing if.
module top;
  logic a, b;
  initial begin
    for (int i = 0; i < 4; i++) begin
      {a, b} = i[1:0];
      $display("a=%0d b=%0d", a, b);
      if (a) cover (b) $display("hit"); else $display("if not taken");
    end
  end
endmodule
