// A case generate construct selects on a type, for each instance by itself.
module sub #(parameter type T = int, parameter int AT = 0);
  case (type(T))
    type(real): initial #AT $display("%0d real", AT);
    type(logic [12:0]): initial #AT $display("%0d logic", AT);
    type(bit [12:0]): initial #AT $display("%0d bit", AT);
    default: initial #AT $display("%0d other", AT);
  endcase
endmodule
module top;
  sub #(.T(bit [12:0]), .AT(1)) s1();
  sub #(.T(real), .AT(2)) s2();
  sub #(.T(int), .AT(3)) s3();
  sub #(.T(bit [0:12]), .AT(4)) s4();
endmodule
