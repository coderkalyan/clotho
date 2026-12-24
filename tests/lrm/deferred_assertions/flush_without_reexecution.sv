// 16.4.2: the process flushes its queue when it resumes, even if it does not reach the
// assertion again. At time 1, f is called with 1 first and then short-circuited away.
module top;
  bit b = 1, c = 1;
  bit a;
  function automatic bit f(bit v);
    p: assert #0 (v) $display("p pass"); else $display("p fail");
    return v;
  endfunction
  always_comb a = b || f(c);
  initial begin
    #1 b = 0;
    b <= 1;
    c <= 0;
    #1 $display("time 2");
    b = 0;
    #1 $finish;
  end
endmodule
