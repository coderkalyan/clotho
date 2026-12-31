// 20.6.2: `$bits` cannot enclose a function that returns a dynamically sized type, which a class is (LRM_NOTES 59).
module top;
  class C; byte a; endclass
  function automatic C make();
    C c = new;
    return c;
  endfunction
  initial
    $display("%0d", $bits(make()));
endmodule
