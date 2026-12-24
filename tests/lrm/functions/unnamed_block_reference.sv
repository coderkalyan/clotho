// 6.21: a variable in an unnamed block cannot be referenced hierarchically.
module top;
  function void f();
    begin
      int n;
      n = 7;
    end
  endfunction

  initial begin
    f();
    $display("%0d", f.n);
  end
endmodule
