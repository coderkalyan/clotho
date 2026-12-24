// 27.3, 11.2.1, 6.23: a scheme takes any constant expression, not only small integers.
// The strings, and the concatenations, differ only above their low 32 bits.
module top;
  parameter S = "send_fast";
  parameter real R = 0.75;
  parameter type T = bit [12:0];
  parameter int A = 8, B = 16;

  function automatic int limit(int x);
    return x + 1;
  endfunction

  case (S)
    "read_fast": initial #1 $display("string read_fast");
    "send_fast": initial #1 $display("string send_fast");
  endcase

  if (R > 0.5)
    initial #2 $display("real above");
  else
    initial #2 $display("real not above");

  case (type(T))
    type(real): initial #3 $display("type real");
    type(bit [12:0]): initial #3 $display("type bit[12:0]");
  endcase

  case ({A, B})
    {32'd9, 32'd16}: initial #4 $display("wide 9 16");
    {32'd8, 32'd16}: initial #4 $display("wide 8 16");
  endcase

  for (genvar i = 0; i < limit(2); i++) begin : g
    initial #(5 + i) $display("function bound %0d", i);
  end
endmodule
