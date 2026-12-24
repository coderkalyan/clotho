// 8.24, 8.18: a method whose prototype is local stays local.
class C;
  extern local function int hidden();
endclass

function int C::hidden();
  return 9;
endfunction

module t;
  C c = new;
  initial $display("%0d", c.hidden());
endmodule
