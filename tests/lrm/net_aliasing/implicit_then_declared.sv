// The alias has already declared n, so a later declaration repeats it.
module top;
  wire a;
  alias a = n; wire n;
endmodule
