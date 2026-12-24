// disable cannot be used on a function, not even by the function itself (9.6.2).
module top;
  function int f(input int a);
    begin : body
      f = 1;
      if (a < 0)
        disable f;
      f = 2;
    end
    f = f + 10;
  endfunction

  initial begin
    $display("%0d", f(-1));
    $display("%0d", f(1));
  end
endmodule
