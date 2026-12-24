// $sformatf is not a constant expression when an argument is a variable.
module sformatf_constant_variable;
  int v = 5;
  localparam string S = $sformatf("%0d", v);
endmodule
