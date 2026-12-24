// 12.5: when all the expressions are signed, the shorter are sign-extended, the
// case expression and an item alike. The second case has a negated literal as
// its item, of the same length as v, so that nothing is extended.
module top;
  logic signed [3:0] v = -1;

  initial begin
    case (v)
      8'sh0f:  $display("v zero-extended");
      2'sb11:  $display("both sign-extended");
      default: $display("default");
    endcase

    case (v)
      -4'sd1:  $display("negated literal");
      default: $display("default");
    endcase
  end
endmodule
