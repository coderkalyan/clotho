// 13.4.1: a call can be selected from like a variable of the return type, with
// the indices of that type.
module top;
  typedef bit [15:10] value_t;

  function value_t f();
    return 6'b101100;
  endfunction

  initial begin
    $display("%b", f()[13:10]);
    $display("%b", f()[15]);
  end
endmodule
