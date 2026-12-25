// Type references may be compared in procedural code too, in an if and as the expression and
// items of a case, for each instance by itself.
module sub #(parameter type T = real, parameter int AT = 1);
  initial begin
    #AT;
    if (type(T) == type(real)) $display("%0d if real", AT);
    else $display("%0d if other", AT);
    case (type(T))
      type(int): $display("%0d case int", AT);
      type(real): $display("%0d case real", AT);
      default: $display("%0d case other", AT);
    endcase
  end
endmodule
module top;
  sub #(.T(real), .AT(1)) s1();
  sub #(.T(int), .AT(2)) s2();
  sub #(.T(logic [31:0]), .AT(3)) s3();
endmodule
