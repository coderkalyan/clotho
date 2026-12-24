// 6.21: a static variable in a named block of a function can be referenced
// hierarchically.
module top;
  function void f();
    begin : blk
      int n;
      n = 7;
    end
  endfunction

  initial begin
    f();
    $display("%0d", f.blk.n);
  end
endmodule
