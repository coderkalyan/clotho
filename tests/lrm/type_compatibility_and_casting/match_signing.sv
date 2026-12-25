// Writing out the default signing of a type leaves it a matching type; changing it does not.
module top;
  localparam bit byte_signed = type(byte signed) == type(byte);
  localparam bit logic_unsigned = type(logic unsigned [3:0]) == type(logic [3:0]);
  localparam bit int_unsigned = type(int unsigned) == type(int);
  initial begin
    $display("byte signed %b", byte_signed);
    $display("logic unsigned %b", logic_unsigned);
    $display("int unsigned %b", int_unsigned);
  end
endmodule
