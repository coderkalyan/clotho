// 12.4.2 and 12.5.3: with unique0, no matching condition or item is no
// violation.
module top;
  int v = 3;

  initial begin
    unique0 if (v == 1) $display("if 1");
    else if (v == 2)    $display("if 2");
    $display("if done");

    unique0 case (v)
      1: $display("case 1");
      2: $display("case 2");
    endcase
    $display("case done");
  end
endmodule
