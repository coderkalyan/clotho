// 13.4.3: the example of the LRM. The function is defined after its use, writes
// its formal and uses its name as the loop variable.
module ram #(parameter ram_depth = 256);
  localparam addr_width = clogb2(ram_depth);
  logic [addr_width-1:0] address;

  function integer clogb2(input [31:0] value);
    value = value - 1;
    for (clogb2 = 0; value > 0; clogb2 = clogb2 + 1)
      value = value >> 1;
  endfunction

  function int address_width();
    return $bits(address);
  endfunction
endmodule

module top;
  ram a();
  ram #(421) b();

  initial begin
    $display("%0d %0d", a.addr_width, a.address_width());
    $display("%0d %0d", b.addr_width, b.address_width());
  end
endmodule
