// 16.3 (Syntax 16-1): a pass statement that takes an else of its own leaves the next else to the assertion.
// 12.4: a single else belongs to the closest previous if that lacks one, here the pass statement.
module top;
  logic a, b;
  initial begin
    for (int i = 0; i < 4; i++) begin
      {a, b} = i[1:0];
      $display("a=%0d b=%0d", a, b);
      assert (a) if (b) $display("if: b true"); else $display("if: b false");
      else $display("if: a failed");
      assert (a) assert (b) else $display("assert: b failed");
      else $display("assert: a failed");
      if (a) begin
        assert (a) if (b) $display("one else: b true"); else $display("one else: b false");
      end
    end
  end
endmodule
