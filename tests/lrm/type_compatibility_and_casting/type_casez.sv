// casez does not compare as === does, and type references have equality operators only.
module top;
  parameter type T = real;
  initial begin
    casez (type(T)) type(real): $display("real"); default: $display("other"); endcase
  end
endmodule
