// 12.8: break leaves a do...while-loop without testing its condition again.
module t;
  int n;

  function bit trace();
    $display("test %0d", n);
    return n < 4;
  endfunction

  initial begin
    n = 0;
    do begin
      n++;
      if (n == 2) break;
    end while (trace());
    $display("done %0d", n);
  end
endmodule
