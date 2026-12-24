module top;
  int tens;
  int units;
  function int divide(input int n, output int rest);
    rest = n % 10;
    return n / 10;
  endfunction
  initial begin
    tens = divide(42, units) + 100;
    $display("tens=%0d units=%0d", tens, units);
  end
endmodule
