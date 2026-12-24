// 12.5: with no match and no default, no item statement executes.
module top;
  int v = 3;

  initial begin
    case (v)
      1: $display("one");
      2: $display("two");
    endcase
    $display("done");
  end
endmodule
