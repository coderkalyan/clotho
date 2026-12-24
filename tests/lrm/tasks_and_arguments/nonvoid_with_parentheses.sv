module top;
  int x;
  function int answer();
    return 42;
  endfunction
  initial begin
    x = answer();
    $display("x=%0d", x);
  end
endmodule
