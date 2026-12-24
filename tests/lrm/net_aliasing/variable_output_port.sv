// A port declared output logic is a variable, which cannot be aliased.
module top(output logic q);
  wire b;
  alias q = b;
endmodule
