// A named block within a function can be disabled; the function goes on after the
// block (9.6.2).
module top;
  function int f(input int a);
    begin : body
      f = 1;
      if (a < 0)
        disable body;
      f = 2;
    end
    f = f + 10;
  endfunction

  initial begin
    $display("%0d", f(-1));
    $display("%0d", f(1));
  end
endmodule
