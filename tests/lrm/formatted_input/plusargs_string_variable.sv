// 21.6: the user_string can be an integral variable interpreted as a string, whose
// leading nulls are ignored, so the conversion for a real destination is known
// only when the call executes.
module plusargs_string_variable;
  logic [16*8:1] user_string;
  real a;
  integer code;
  initial begin
    for (int i = 0; i < 2; i++) begin
      if (i == 0) user_string = "LOW=%f";
      else user_string = "HIGH=%e";
      code = $value$plusargs(user_string, a);
      $display("%b %f", code != 0, a);
    end
  end
endmodule
